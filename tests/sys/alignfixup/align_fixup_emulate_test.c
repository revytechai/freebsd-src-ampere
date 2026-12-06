/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the emulator of the alignment fault fixup: the load and store forms
 * that are emulated, DC ZVA and the prefetch that is skipped.
 */

#include <sys/param.h>

#include <errno.h>
#include <string.h>

#include "align_fixup_emul.h"
#include <sys/platform_quirks.h>

#include <atf-c.h>

#include "align_fixup_model.h"

/* LDR X0, [X1, #8] with X1 = &buf[1]: an unaligned 8-byte load. */
ATF_TC_WITHOUT_HEAD(emulate_ldr_ok);
ATF_TC_BODY(emulate_ldr_ok, tc)
{
	struct af_regs r;
	u_int i;

	for (i = 0; i < sizeof(buf); i++)
		buf[i] = i;
	regs_init(&r);
	r.x[1] = (uintptr_t)buf + 1;
	ATF_CHECK_EQ(emu(0xf9400420, &r, (uintptr_t)buf + 9), 1);
	ATF_CHECK_EQ(r.x[0], 0x100f0e0d0c0b0a09ULL);
	ATF_CHECK(dev_calls >= 1);
}

/* STP X0, X1, [X2], #16 (post-index): writeback, both halves stored. */
ATF_TC_WITHOUT_HEAD(emulate_stp_post);
ATF_TC_BODY(emulate_stp_post, tc)
{
	struct af_regs r;

	memset(buf, 0, sizeof(buf));
	regs_init(&r);
	r.x[0] = 0x1111111111111111ULL;
	r.x[1] = 0x2222222222222222ULL;
	r.x[2] = (uintptr_t)buf + 4;
	ATF_CHECK_EQ(emu(0xa8810440, &r, (uintptr_t)buf + 4), 1);
	ATF_CHECK_EQ(mem_read((uintptr_t)buf + 4, 8), 0x1111111111111111ULL);
	ATF_CHECK_EQ(mem_read((uintptr_t)buf + 12, 8), 0x2222222222222222ULL);
	ATF_CHECK_EQ(r.x[2], (uintptr_t)buf + 20);
}

ATF_TC_WITHOUT_HEAD(emulate_dczva);
ATF_TC_BODY(emulate_dczva, tc)
{
	struct af_regs r;

	memset(buf, 0xff, sizeof(buf));
	regs_init(&r);
	r.x[3] = (uintptr_t)buf + 70;
	ATF_CHECK_EQ(emu(0xd50b7423, &r, (uintptr_t)buf + 70), 1);
	ATF_CHECK_EQ(buf[63], 0xff);
	ATF_CHECK_EQ(buf[64], 0);
	ATF_CHECK_EQ(buf[127], 0);
	/* An unknown or odd block size is refused. */
	ATF_CHECK_EQ(af_emulate(0xd50b7423, &r, (uintptr_t)buf + 70, 0,
	    isdev, NULL), 0);
	ATF_CHECK_EQ(af_emulate(0xd50b7423, &r, (uintptr_t)buf + 70, 48,
	    isdev, NULL), 0);
}

/*
 * The zeroing block size must be a power of two of at least eight bytes:
 * the block is zeroed in eight-byte pieces, and the address of the block
 * is aligned down to it.
 */
ATF_TC_WITHOUT_HEAD(emulate_dczva_block_sizes);
ATF_TC_BODY(emulate_dczva_block_sizes, tc)
{
	struct af_regs r;

	/* Eight and sixteen bytes: the block is zeroed. */
	memset(buf, 0xff, sizeof(buf));
	regs_init(&r);
	r.x[3] = (uintptr_t)buf + 64;
	ATF_CHECK_EQ(af_emulate(0xd50b7423, &r, (uintptr_t)buf + 64, 8,
	    isdev, NULL), 1);
	ATF_CHECK_EQ(buf[64], 0);
	memset(buf, 0xff, sizeof(buf));
	regs_init(&r);
	r.x[3] = (uintptr_t)buf + 64;
	ATF_CHECK_EQ(af_emulate(0xd50b7423, &r, (uintptr_t)buf + 64, 16,
	    isdev, NULL), 1);
	ATF_CHECK_EQ(buf[64], 0);
	ATF_CHECK_EQ(buf[79], 0);
	ATF_CHECK_EQ(buf[80], 0xff);
	/* Twenty-four bytes: not a power of two, and refused. */
	memset(buf, 0xff, sizeof(buf));
	regs_init(&r);
	r.x[3] = (uintptr_t)buf + 64;
	ATF_CHECK_EQ(af_emulate(0xd50b7423, &r, (uintptr_t)buf + 64, 24,
	    isdev, NULL), 0);
	ATF_CHECK_EQ(buf[64], 0xff);
}

/* A block smaller than the 8-byte store is refused and writes nothing. */
ATF_TC_WITHOUT_HEAD(emulate_dczva_small_block);
ATF_TC_BODY(emulate_dczva_small_block, tc)
{
	struct af_regs r;
	u_int i;

	for (i = 1; i < 8; i++) {
		memset(buf, 0xff, sizeof(buf));
		regs_init(&r);
		r.x[3] = (uintptr_t)buf + 64;
		/* 4 is a power of two: only the size test refuses it. */
		ATF_CHECK_EQ(af_emulate(0xd50b7423, &r, (uintptr_t)buf + 64, i,
		    isdev, NULL), 0);
		ATF_CHECK_EQ(buf[64], 0xff);
		ATF_CHECK_EQ(buf[68], 0xff);
		ATF_CHECK_EQ(buf[71], 0xff);
	}
	/* The smallest honourable block still works and stays inside. */
	memset(buf, 0xff, sizeof(buf));
	regs_init(&r);
	r.x[3] = (uintptr_t)buf + 64;
	ATF_CHECK_EQ(af_emulate(0xd50b7423, &r, (uintptr_t)buf + 64, 8,
	    isdev, NULL), 1);
	ATF_CHECK_EQ(buf[64], 0);
	ATF_CHECK_EQ(buf[71], 0);
	ATF_CHECK_EQ(buf[72], 0xff);
}

/*
 * PRFM makes no access, but it is held to the rule of every other one: its
 * address is the faulting address and it is Device memory.  PRFUM (the
 * unscaled form) is skipped the same way; the pre and post indexed forms
 * are unallocated and refused, with the base left alone.
 */
ATF_TC_WITHOUT_HEAD(emulate_prfm_skipped);
ATF_TC_BODY(emulate_prfm_skipped, tc)
{
	struct af_regs r, before;

	regs_init(&r);
	r.x[1] = 0xdead0000;
	/* PRFM PLDL1KEEP,[X1]: the fault address is the address. */
	ATF_CHECK_EQ(emu(0xf9800020, &r, 0xdead0000), 1);
	/* The address is not the faulting address: refused. */
	ATF_CHECK_EQ(emu(0xf9800020, &r, 0xdead0008), 0);
	/* PRFUM PLDL1KEEP,[X1,#0]: skipped like PRFM. */
	ATF_CHECK_EQ(emu(0xf8800020, &r, 0xdead0000), 1);
	/* PRFM with a post or a pre index (unallocated): refused. */
	before = r;
	ATF_CHECK_EQ(emu(0xf8800420, &r, 0xdead0000), 0);
	ATF_CHECK_EQ(emu(0xf8800c20, &r, 0xdead0000), 0);
	ATF_CHECK(memcmp(&r, &before, sizeof(r)) == 0);
}

/*
 * LDPSW writes X registers: each word is sign-extended to 64 bits (the
 * hardware gives 0xffffffff80000000 for the word 0x80000000).
 */
ATF_TC_WITHOUT_HEAD(emulate_ldpsw);
ATF_TC_BODY(emulate_ldpsw, tc)
{
	struct af_regs r;

	memset(buf, 0, sizeof(buf));
	*(uint32_t *)(buf + 8) = 0x80000000;
	*(uint32_t *)(buf + 12) = 0x00000001;
	regs_init(&r);
	r.x[2] = (uintptr_t)buf + 8;
	/* LDPSW X0, X1, [X2, #0] */
	ATF_CHECK_EQ(emu(0x69400440, &r, (uintptr_t)buf + 8), 1);
	ATF_CHECK_EQ(r.x[0], 0xffffffff80000000ULL);
	ATF_CHECK_EQ(r.x[1], 0x0000000000000001ULL);
	/* The largest positive word and the smallest negative one. */
	*(uint32_t *)(buf + 8) = 0x7fffffff;
	*(uint32_t *)(buf + 12) = 0xffffffff;
	regs_init(&r);
	r.x[2] = (uintptr_t)buf + 8;
	ATF_CHECK_EQ(emu(0x69400440, &r, (uintptr_t)buf + 8), 1);
	ATF_CHECK_EQ(r.x[0], 0x000000007fffffffULL);
	ATF_CHECK_EQ(r.x[1], 0xffffffffffffffffULL);
}

/*
 * The addressing modes of the load/store register class: the unsigned
 * immediate, the unscaled, the post-index and the pre-index forms.  The
 * encodings are the ones an assembler makes.  The offsets are from the
 * start of the buffer.
 */
struct ldr_mode_case {
	uint32_t insn;
	uint64_t base;		/* the base register before the access */
	uint64_t far;		/* the faulting address */
	uint64_t value;		/* the value that is loaded */
	uint64_t base_after;	/* the base register after the access */
	const char *what;
};

static const struct ldr_mode_case ldr_modes[] = {
	{ 0xf9400420, 0, 8, 0x0f0e0d0c0b0a0908ULL, 0,
	    "the unsigned immediate form" },
	{ 0xf85f8020, 16, 8, 0x0f0e0d0c0b0a0908ULL, 16,
	    "the unscaled form" },
	{ 0xf8408420, 0, 0, 0x0706050403020100ULL, 8,
	    "the post-index form" },
	{ 0xf85f8c20, 16, 8, 0x0f0e0d0c0b0a0908ULL, 8,
	    "the pre-index form" },
};

ATF_TC_WITHOUT_HEAD(emulate_ldr_modes);
ATF_TC_BODY(emulate_ldr_modes, tc)
{
	struct af_regs r;
	u_int i;

	for (i = 0; i < nitems(ldr_modes); i++) {
		memset(buf, 0, sizeof(buf));
		for (unsigned j = 0; j < sizeof(buf); j++)
			buf[j] = j;
		regs_init(&r);
		r.x[1] = (uintptr_t)buf + ldr_modes[i].base;
		ATF_CHECK_MSG(emu(ldr_modes[i].insn, &r,
		    (uintptr_t)buf + ldr_modes[i].far) == 1, "%s: not emulated",
		    ldr_modes[i].what);
		ATF_CHECK_MSG(r.x[0] == ldr_modes[i].value, "%s: value",
		    ldr_modes[i].what);
		ATF_CHECK_MSG(r.x[1] ==
		    (uintptr_t)buf + ldr_modes[i].base_after,
		    "%s: the base register", ldr_modes[i].what);
	}
	/* LDTR X0, [X1]: the unprivileged form is refused. */
	regs_init(&r);
	r.x[1] = (uintptr_t)buf;
	ATF_CHECK_EQ(emu(0xf8400820, &r, (uintptr_t)buf), 0);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, emulate_ldr_ok);
	ATF_TP_ADD_TC(tp, emulate_stp_post);
	ATF_TP_ADD_TC(tp, emulate_dczva);
	ATF_TP_ADD_TC(tp, emulate_dczva_block_sizes);
	ATF_TP_ADD_TC(tp, emulate_dczva_small_block);
	ATF_TP_ADD_TC(tp, emulate_prfm_skipped);
	ATF_TP_ADD_TC(tp, emulate_ldpsw);
	ATF_TP_ADD_TC(tp, emulate_ldr_modes);
	return (atf_no_error());
}
