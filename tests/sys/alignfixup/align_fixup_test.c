/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the pure helpers of the arm64 kernel alignment-fault fixup
 * (sys/arm64/arm64/align_fixup_subr.h): piecewise little-endian memory
 * access, sign extension and register-offset extension, and the coupling of
 * the fixup with the quirks of the platform.
 */

#include <sys/param.h>

#include <errno.h>
#include <string.h>

#include "align_fixup_subr.h"
#include <sys/platform_quirks.h>

#include <atf-c.h>

static uint8_t buf[128] __aligned(64);

/* The decoder's Device-memory oracle: a test knob. */
static int dev_answer;
static int dev_calls;
/* Nonzero: addresses at or above it are not Device memory. */
static uint64_t dev_limit;
/* Nonzero: the page starting here is not Device memory. */
static uint64_t dev_hole;

static int
isdev(uint64_t addr, int write, void *arg)
{
	(void)addr; (void)write; (void)arg;
	dev_calls++;
	if (dev_limit != 0 && addr >= dev_limit)
		return (0);
	if (dev_hole != 0 && addr - dev_hole < 0x1000)
		return (0);
	return (dev_answer);
}

static int
emu(uint32_t insn, struct af_regs *r, uint64_t far)
{
	return (af_emulate(insn, r, far, 64, isdev, NULL));
}

static void
regs_init(struct af_regs *r)
{
	u_int i;

	for (i = 0; i < 31; i++)
		r->x[i] = 0x1000 + i;
	r->x[31] = 0;
	r->sp = 0x2000;
	dev_answer = 1;
	dev_calls = 0;
	dev_limit = 0;
	dev_hole = 0;
}

ATF_TC_WITHOUT_HEAD(write_read_roundtrip);
ATF_TC_BODY(write_read_roundtrip, tc)
{
	uintptr_t a = (uintptr_t)buf;
	u_int off, n;

	for (n = 1; n <= 8; n++) {
		for (off = 0; off < 8; off++) {
			memset(buf, 0xa5, sizeof(buf));
			mem_write(a + off, n, 0x1122334455667788ULL);
			ATF_CHECK_EQ(mem_read(a + off, n),
			    n == 8 ? 0x1122334455667788ULL :
			    0x1122334455667788ULL & ((1ULL << (n * 8)) - 1));
		}
	}
}

ATF_TC_WITHOUT_HEAD(write_is_little_endian_and_exact);
ATF_TC_BODY(write_is_little_endian_and_exact, tc)
{
	memset(buf, 0xa5, sizeof(buf));
	/* An unaligned dword: bytes land in order, neighbours untouched. */
	mem_write((uintptr_t)buf + 3, 4, 0x04030201ULL);
	ATF_CHECK_EQ(buf[2], 0xa5);
	ATF_CHECK_EQ(buf[3], 0x01);
	ATF_CHECK_EQ(buf[4], 0x02);
	ATF_CHECK_EQ(buf[5], 0x03);
	ATF_CHECK_EQ(buf[6], 0x04);
	ATF_CHECK_EQ(buf[7], 0xa5);
}

ATF_TC_WITHOUT_HEAD(read_assembles_unaligned);
ATF_TC_BODY(read_assembles_unaligned, tc)
{
	u_int i;

	for (i = 0; i < sizeof(buf); i++)
		buf[i] = i + 1;
	ATF_CHECK_EQ(mem_read((uintptr_t)buf + 1, 8), 0x0908070605040302ULL);
	ATF_CHECK_EQ(mem_read((uintptr_t)buf + 5, 2), 0x0706ULL);
	ATF_CHECK_EQ(mem_read((uintptr_t)buf + 7, 4), 0x0b0a0908ULL);
}

ATF_TC_WITHOUT_HEAD(sext_widths);
ATF_TC_BODY(sext_widths, tc)
{
	ATF_CHECK_EQ(sext(0x80, 8), 0xffffffffffffff80ULL);
	ATF_CHECK_EQ(sext(0x7f, 8), 0x7fULL);
	ATF_CHECK_EQ(sext(0x8000, 16), 0xffffffffffff8000ULL);
	ATF_CHECK_EQ(sext(0x80000000ULL, 32), 0xffffffff80000000ULL);
	ATF_CHECK_EQ(sext(0x1ff, 9), ~0ULL);
	ATF_CHECK_EQ(sext(0x0ff, 9), 0xffULL);
	ATF_CHECK_EQ(sext(0x123456789abcdef0ULL, 64), 0x123456789abcdef0ULL);
	/* Bits above the field are ignored. */
	ATF_CHECK_EQ(sext(0x1ff00, 8), 0ULL);
}

ATF_TC_WITHOUT_HEAD(extend_reg_options);
ATF_TC_BODY(extend_reg_options, tc)
{
	uint64_t v = 0xfffffffe00000004ULL;

	/* UXTW */
	ATF_CHECK_EQ(extend_reg(v, 2, 0), 4ULL);
	/* LSL */
	ATF_CHECK_EQ(extend_reg(v, 3, 0), v);
	ATF_CHECK_EQ(extend_reg(v, 3, 2), v << 2);
	ATF_CHECK_EQ(extend_reg(0x80000000ULL, 6, 0),
	    0xffffffff80000000ULL);
	/* SXTX */
	ATF_CHECK_EQ(extend_reg(v, 7, 0), v);
	/* reserved */
	ATF_CHECK_EQ(extend_reg(v, 0, 0), 0ULL);
	ATF_CHECK_EQ(extend_reg(v, 1, 0), 0ULL);
}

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
 * mem_read reads little-endian whatever the host.  (An 8-byte piece is only
 * taken at offset 0, as n is at most 8, so OR-ing it or assigning it is the
 * same value: no test can tell, and none claims to.)
 */
ATF_TC_WITHOUT_HEAD(mem_read_wide);
ATF_TC_BODY(mem_read_wide, tc)
{
	u_int i;

	for (i = 0; i < 16; i++)
		buf[i] = i + 1;
	ATF_CHECK_EQ(mem_read((uintptr_t)buf, 8), 0x0807060504030201ULL);
	ATF_CHECK_EQ(mem_read((uintptr_t)buf + 1, 8), 0x0908070605040302ULL);
}

/* An access that runs past the end of Device memory is refused, untouched. */
ATF_TC_WITHOUT_HEAD(refuse_runs_off_device);
ATF_TC_BODY(refuse_runs_off_device, tc)
{
	struct af_regs r;

	/* STP of 16 bytes at buf+8; the last 8 bytes lie in Normal memory. */
	memset(buf, 0x5a, sizeof(buf));
	regs_init(&r);
	r.x[0] = 0x1111111111111111ULL;
	r.x[1] = 0x2222222222222222ULL;
	r.x[2] = (uintptr_t)buf + 8;
	dev_limit = (uintptr_t)buf + 16;
	/* FAR and the first byte are Device, the last byte is not. */
	ATF_CHECK_EQ(emu(0xa9000440, &r, (uintptr_t)buf + 8), 0);
	ATF_CHECK_EQ(buf[8], 0x5a);
	ATF_CHECK_EQ(buf[16], 0x5a);
	/* The same access wholly inside Device memory is emulated. */
	dev_limit = 0;
	ATF_CHECK_EQ(emu(0xa9000440, &r, (uintptr_t)buf + 8), 1);
	ATF_CHECK_EQ(buf[8], 0x11);
	ATF_CHECK_EQ(buf[23], 0x22);
}

/* A page boundary inside a DC ZVA block is asked about too. */
ATF_TC_WITHOUT_HEAD(refuse_page_boundary);
ATF_TC_BODY(refuse_page_boundary, tc)
{
	uint64_t p = 0x10000000UL;
	struct af_regs r;

	regs_init(&r);
	ATF_CHECK_EQ(af_target_ok(p - 0x2000, 0x4000, p, 0, isdev, NULL), 1);
	/* First and last byte are Device; one page in the middle is not. */
	dev_hole = p;
	ATF_CHECK_EQ(af_target_ok(p - 0x2000, 0x4000, p - 0x2000, 0, isdev,
	    NULL), 0);
	dev_hole = 0;
	ATF_CHECK_EQ(af_target_ok(p - 0x2000, 0x4000, p - 0x2000, 0, isdev,
	    NULL), 1);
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

/* Refusals leave the register file and memory untouched. */
static void
check_refused(uint32_t insn, uint64_t far)
{
	struct af_regs r, before;
	uint8_t mem[sizeof(buf)];

	memset(buf, 0x5a, sizeof(buf));
	memcpy(mem, buf, sizeof(buf));
	regs_init(&r);
	/*
	 * The base register and the fault address describe the same access,
	 * so that a refusal can only be the refusal of the instruction
	 * class: with an address outside the access, an instruction that
	 * should not be emulated would be refused by the address check
	 * instead, and the test would pass for the wrong reason.
	 */
	r.x[1] = (uintptr_t)buf + 8;
	r.x[2] = (uintptr_t)buf + 8;
	before = r;
	ATF_CHECK_MSG(emu(insn, &r, far) == 0, "insn %08x emulated", insn);
	ATF_CHECK(memcmp(&r, &before, sizeof(r)) == 0);
	ATF_CHECK(memcmp(buf, mem, sizeof(buf)) == 0);
}

ATF_TC_WITHOUT_HEAD(refuse_atomics);
ATF_TC_BODY(refuse_atomics, tc)
{
	uint64_t far = (uintptr_t)buf + 8;

	check_refused(0xf8210041, far);	/* LDADD X1, X1, [X2] */
	check_refused(0xf8213041, far);	/* LDSET X1, X1, [X2] */
	check_refused(0xb8e08041, far);	/* SWPAL W0, W1, [X2] */
	check_refused(0xc8a07c41, far);	/* CAS X0, X1, [X2] */
}

ATF_TC_WITHOUT_HEAD(refuse_exclusives);
ATF_TC_BODY(refuse_exclusives, tc)
{
	uint64_t far = (uintptr_t)buf + 8;

	check_refused(0xc85f7c20, far);	/* LDXR X0, [X1] */
	check_refused(0xc8027c20, far);	/* STXR W2, X0, [X1] */
	check_refused(0xc8dffc20, far);	/* LDAR X0, [X1] */
	check_refused(0xc89ffc20, far);	/* STLR X0, [X1] */
}

ATF_TC_WITHOUT_HEAD(refuse_vector);
ATF_TC_BODY(refuse_vector, tc)
{
	uint64_t far = (uintptr_t)buf + 8;

	check_refused(0x3dc00020, far);	/* LDR Q0, [X1] */
	check_refused(0xfd400020, far);	/* LDR D0, [X1] */
	check_refused(0xad400440, far);	/* LDP Q0, Q1, [X2] */
	check_refused(0x6d400440, far);	/* LDP D0, D1, [X2] */
	check_refused(0xbc400420, far);	/* LDR S0, [X1], #0 (post) */
}

ATF_TC_WITHOUT_HEAD(refuse_other_forms);
ATF_TC_BODY(refuse_other_forms, tc)
{
	uint64_t far = (uintptr_t)buf + 8;

	check_refused(0xf8400820, far);	/* LDTR X0, [X1] */
	check_refused(0x58000040, far);	/* LDR X0, literal */
	/* reserved pair */
	check_refused(0xa9000440 | (1U << 30) | (1U << 31), far);
	check_refused(0x69000440, far);	/* STGP-class: opc 01 store */
	check_refused(0xd503201f, far);	/* NOP */
}

ATF_TC_WITHOUT_HEAD(refuse_far_mismatch);
ATF_TC_BODY(refuse_far_mismatch, tc)
{
	struct af_regs r;

	/* LDR X0, [X1]: accesses buf+8..buf+15. */
	regs_init(&r);
	r.x[1] = (uintptr_t)buf + 8;
	ATF_CHECK_EQ(emu(0xf9400020, &r, (uintptr_t)buf + 16), 0);
	ATF_CHECK_EQ(emu(0xf9400020, &r, (uintptr_t)buf + 7), 0);
	ATF_CHECK_EQ(emu(0xf9400020, &r, 0), 0);
	ATF_CHECK_EQ(dev_calls, 0);
	/* Inside the access it is accepted. */
	ATF_CHECK_EQ(emu(0xf9400020, &r, (uintptr_t)buf + 8), 1);
	/* LDP X0, X1, [X2]: 16 bytes; one past the end is refused. */
	r.x[2] = (uintptr_t)buf + 16;
	ATF_CHECK_EQ(emu(0xa9400440, &r, (uintptr_t)buf + 32), 0);
	ATF_CHECK_EQ(emu(0xa9400440, &r, (uintptr_t)buf + 31), 1);
	/* DC ZVA: FAR outside the block is refused. */
	r.x[3] = (uintptr_t)buf + 70;
	ATF_CHECK_EQ(emu(0xd50b7423, &r, (uintptr_t)buf + 128), 0);
}

ATF_TC_WITHOUT_HEAD(refuse_not_device);
ATF_TC_BODY(refuse_not_device, tc)
{
	struct af_regs r;

	regs_init(&r);
	dev_answer = 0;
	r.x[1] = (uintptr_t)buf + 8;
	r.x[2] = (uintptr_t)buf + 16;
	r.x[3] = (uintptr_t)buf + 64;
	ATF_CHECK_EQ(emu(0xf9400020, &r, (uintptr_t)buf + 8), 0);   /* LDR */
	ATF_CHECK_EQ(emu(0xf9000020, &r, (uintptr_t)buf + 8), 0);   /* STR */
	ATF_CHECK_EQ(emu(0xa9400440, &r, (uintptr_t)buf + 16), 0);  /* LDP */
	ATF_CHECK_EQ(emu(0xd50b7423, &r, (uintptr_t)buf + 64), 0);  /* DC ZVA */
	ATF_CHECK(dev_calls == 4);
}

/*
 * The fixup and the quirks of the platform are gated together: the fixup
 * is on where the platform needs it, and where the forced device mappings
 * are in effect, because a Device mapping faults without it.
 */
ATF_TC_WITHOUT_HEAD(the_fixup_and_the_quirks);
ATF_TC_BODY(the_fixup_and_the_quirks, tc)
{
	unsigned int flags;

	/* The platform needs the fixup: it is on, whatever the setting. */
	flags = PQ_ALIGN_FIXUP;
	ATF_CHECK_EQ(platform_align_fixup_required_in(flags, 0), 1);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_AUTO, flags, 0),
	    1);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_OFF, flags, 0), 1);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_ON, flags, 0), 1);

	/* The forced device mappings need it too. */
	flags = PQ_PCIE_DEVICE_MAPPINGS;
	ATF_CHECK_EQ(platform_align_fixup_required_in(flags, 0), 0);
	ATF_CHECK_EQ(platform_align_fixup_required_in(flags, 1), 1);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_OFF, flags, 1), 1);

	/* Another platform: the fixup follows the setting. */
	flags = PQ_QUIRK_NONE;
	ATF_CHECK_EQ(platform_align_fixup_required_in(flags, 0), 0);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_AUTO, flags, 0),
	    0);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_OFF, flags, 0), 0);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_ON, flags, 0), 1);
}

/*
 * The fixup that is only asked for can be turned off again; the one that
 * is required cannot.  The two are apart, or "off" would be refused on a
 * machine that needs nothing.
 */
ATF_TC_WITHOUT_HEAD(the_fixup_that_is_only_asked_for);
ATF_TC_BODY(the_fixup_that_is_only_asked_for, tc)
{

	/* Asked for, not needed: on, and off again. */
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_ON, PQ_QUIRK_NONE,
	    0), 1);
	ATF_CHECK_EQ(platform_align_fixup_required_in(PQ_QUIRK_NONE, 0), 0);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_OFF, PQ_QUIRK_NONE,
	    0), 0);
	/* Needed by the platform: off is refused, so it stays on. */
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_OFF,
	    PQ_ALIGN_FIXUP, 0), 1);
	/* Needed by the forced mappings: the same. */
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_OFF,
	    PQ_QUIRK_NONE, 1), 1);
}

/*
 * The rules of the production path: the instruction that faulted must be
 * one of the kernel's own, and it must be aligned, and the fixup steps
 * over it.
 */
ATF_TC_WITHOUT_HEAD(the_production_rules);
ATF_TC_BODY(the_production_rules, tc)
{
	uint64_t elr = 0xffff000000000000UL;

	/* In the kernel, and aligned: the fixup may step over it. */
	ATF_CHECK(af_kern_pc_ok(elr, 0xffff000000000000UL));
	ATF_CHECK(af_kern_pc_ok(elr + 4, 0xffff000000000000UL));
	/* Not aligned: an instruction is always four bytes. */
	ATF_CHECK(!af_kern_pc_ok(elr + 1, 0xffff000000000000UL));
	ATF_CHECK(!af_kern_pc_ok(elr + 2, 0xffff000000000000UL));
	ATF_CHECK(!af_kern_pc_ok(elr + 3, 0xffff000000000000UL));
	/* Not in the kernel: a program is not fixed up. */
	ATF_CHECK(!af_kern_pc_ok(0x1000, 0xffff000000000000UL));
	ATF_CHECK(!af_kern_pc_ok(0xffff000000000000UL - 4,
	    0xffff000000000000UL));
	/* The step over the instruction that faulted. */
	elr = 0xffff000000001000UL;
	af_fixup_step(&elr);
	ATF_CHECK_EQ(elr, 0xffff000000001004UL);
	af_fixup_step(&elr);
	ATF_CHECK_EQ(elr, 0xffff000000001008UL);
}

ATF_TC_WITHOUT_HEAD(attr_device);
ATF_TC_BODY(attr_device, tc)
{
	u_int a;

	/*
	 * PAR_EL1.ATTR is the attribute encoding of MAIR_EL1, not an index:
	 * the upper nibble is 0000 for Device memory of any kind.
	 */
	ATF_CHECK(af_attr_is_device(0x00));	/* Device-nGnRnE */
	ATF_CHECK(af_attr_is_device(0x04));	/* Device-nGnRE */
	ATF_CHECK(af_attr_is_device(0x08));	/* Device-nGRE */
	ATF_CHECK(af_attr_is_device(0x0c));	/* Device-GRE */
	/* The Normal attributes are not Device. */
	ATF_CHECK(!af_attr_is_device(0x44));	/* non-cacheable */
	ATF_CHECK(!af_attr_is_device(0xbb));	/* write-through */
	ATF_CHECK(!af_attr_is_device(0xf0));	/* tagged */
	ATF_CHECK(!af_attr_is_device(0xff));	/* write-back */
	/* The boundary of the Device nibble. */
	ATF_CHECK(af_attr_is_device(0x0f));
	ATF_CHECK(!af_attr_is_device(0x10));
	for (a = 0x10; a <= 0xff; a++)
		ATF_CHECK(!af_attr_is_device(a));
	/* Bits above the attribute byte are ignored. */
	ATF_CHECK(af_attr_is_device(0x100));
	ATF_CHECK(af_attr_is_device(0x0100000000000004ULL));
	ATF_CHECK(!af_attr_is_device(0x0100000000000044ULL));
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
 * The production path: the fault is emulated on the registers given, and
 * the instruction that faulted is stepped over.  The link register and
 * the stack pointer are the ones of the fault.
 */
ATF_TC_WITHOUT_HEAD(the_production_glue);
ATF_TC_BODY(the_production_glue, tc)
{
	struct af_fault f;
	u_int i;

	for (i = 0; i < sizeof(buf); i++)
		buf[i] = i;
	dev_answer = 1;
	dev_calls = 0;
	memset(&f, 0, sizeof(f));
	f.x[1] = (uintptr_t)buf + 1;
	f.x[30] = 0xdeadbeefULL;	/* the link register */
	f.sp = 0x2000;
	f.elr = 0xffff000000001000UL;
	f.far = (uintptr_t)buf + 9;
	/* LDR X0, [X1, #8]: an unaligned eight-byte load. */
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xf9400420, 64, isdev, NULL), 1);
	ATF_CHECK_EQ(f.x[0], 0x100f0e0d0c0b0a09ULL);
	/* The instruction that faulted is stepped over. */
	ATF_CHECK_EQ(f.elr, 0xffff000000001004UL);
	/* The link register and the stack pointer are the ones of the fault. */
	ATF_CHECK_EQ(f.x[30], 0xdeadbeefULL);
	ATF_CHECK_EQ(f.sp, 0x2000);
	/* An access that is not Device memory is refused, and nothing moves. */
	memset(&f, 0, sizeof(f));
	f.x[1] = (uintptr_t)buf + 1;
	f.elr = 0xffff000000001000UL;
	f.far = (uintptr_t)buf + 9;
	dev_answer = 0;
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xf9400420, 64, isdev, NULL), 0);
	ATF_CHECK_EQ(f.elr, 0xffff000000001000UL);
	ATF_CHECK_EQ(f.x[0], 0);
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

/* CPD-OFF -- the ATF test list is the same boilerplate in every test file */
ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, the_fixup_and_the_quirks);
	ATF_TP_ADD_TC(tp, the_fixup_that_is_only_asked_for);
	ATF_TP_ADD_TC(tp, the_production_rules);
	ATF_TP_ADD_TC(tp, the_production_glue);
	ATF_TP_ADD_TC(tp, emulate_ldpsw);
	ATF_TP_ADD_TC(tp, attr_device);
	ATF_TP_ADD_TC(tp, write_read_roundtrip);
	ATF_TP_ADD_TC(tp, write_is_little_endian_and_exact);
	ATF_TP_ADD_TC(tp, read_assembles_unaligned);
	ATF_TP_ADD_TC(tp, sext_widths);
	ATF_TP_ADD_TC(tp, extend_reg_options);
	ATF_TP_ADD_TC(tp, emulate_ldr_ok);
	ATF_TP_ADD_TC(tp, emulate_ldr_modes);
	ATF_TP_ADD_TC(tp, emulate_stp_post);
	ATF_TP_ADD_TC(tp, emulate_dczva);
	ATF_TP_ADD_TC(tp, emulate_dczva_block_sizes);
	ATF_TP_ADD_TC(tp, emulate_dczva_small_block);
	ATF_TP_ADD_TC(tp, mem_read_wide);
	ATF_TP_ADD_TC(tp, emulate_prfm_skipped);
	ATF_TP_ADD_TC(tp, refuse_atomics);
	ATF_TP_ADD_TC(tp, refuse_exclusives);
	ATF_TP_ADD_TC(tp, refuse_vector);
	ATF_TP_ADD_TC(tp, refuse_other_forms);
	ATF_TP_ADD_TC(tp, refuse_far_mismatch);
	ATF_TP_ADD_TC(tp, refuse_not_device);
	ATF_TP_ADD_TC(tp, refuse_runs_off_device);
	ATF_TP_ADD_TC(tp, refuse_page_boundary);
	return (atf_no_error());
}
/* CPD-ON */
