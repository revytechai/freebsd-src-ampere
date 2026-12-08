/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the glue of the alignment fault fixup: its edges, the
 * prefetch with write-back, the prefetch held to the fault address, and the
 * sign extension of LDPSW.
 */

#include <sys/param.h>
#include <sys/mman.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "align_fixup_emul.h"

#include <atf-c.h>

#include "weird_fixup_verdict.h"

/* The rules of the glue at their edges. */
ATF_TC_WITHOUT_HEAD(weird_glue_edges);
ATF_TC_BODY(weird_glue_edges, tc)
{
	static const uint64_t kernel_start = 0xffff000000000000ULL;
	struct af_fault f, before;
	uint64_t elr;
	unsigned int i;

	/* The program counter: one byte before the kernel, at it, after it. */
	ATF_CHECK(!af_kern_pc_ok(kernel_start - 1, kernel_start));
	ATF_CHECK(!af_kern_pc_ok(kernel_start - 4, kernel_start));
	ATF_CHECK(af_kern_pc_ok(kernel_start, kernel_start));
	ATF_CHECK(!af_kern_pc_ok(kernel_start + 1, kernel_start));
	ATF_CHECK(!af_kern_pc_ok(kernel_start + 2, kernel_start));
	ATF_CHECK(!af_kern_pc_ok(kernel_start + 3, kernel_start));
	ATF_CHECK(af_kern_pc_ok(kernel_start + 4, kernel_start));
	ATF_CHECK(af_kern_pc_ok(UINT64_MAX - 3, kernel_start));
	ATF_CHECK(!af_kern_pc_ok(UINT64_MAX, kernel_start));
	ATF_CHECK(!af_kern_pc_ok(0, kernel_start));
	/* A kernel that starts at zero: everything aligned is the kernel. */
	ATF_CHECK(af_kern_pc_ok(0, 0));
	ATF_CHECK(!af_kern_pc_ok(2, 0));
	/* The step wraps around the address space and stays four bytes. */
	elr = UINT64_MAX - 3;
	af_fixup_step(&elr);
	ATF_CHECK_EQ(elr, 0);

	/* A refused fault changes nothing, whatever the registers are. */
	arena_setup();
	memset(&f, 0, sizeof(f));
	for (i = 0; i < 31; i++)
		f.x[i] = 0x1111111100000000ULL + i;
	f.sp = 0x2222;
	f.elr = kernel_start + 8;
	f.far = arena_base;
	before = f;
	/* LDXR X0, [X1]: an exclusive is never emulated. */
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xc85f7c20, 64, device_oracle, NULL),
	    0);
	ATF_CHECK(memcmp(&f, &before, sizeof(f)) == 0);
	/* An accepted one steps the program counter by four, no more. */
	memset(arena, 0x5a, ARENA_SIZE);
	f.x[1] = arena_base + 8;
	f.far = arena_base + 8;
	before = f;
	/* LDR X0, [X1] */
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xf9400020, 64, device_oracle, NULL),
	    1);
	ATF_CHECK_EQ(f.elr, before.elr + 4);
	ATF_CHECK_EQ(f.x[0], 0x5a5a5a5a5a5a5a5aULL);
	for (i = 1; i < 31; i++)
		ATF_CHECK_EQ(f.x[i], before.x[i]);
	ATF_CHECK_EQ(f.sp, before.sp);

	/* The link register is a register: LDR X30, [X1] loads it. */
	memset(arena, 0x77, ARENA_SIZE);
	f.far = f.x[1] = arena_base + 16;
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xf940003e, 64, device_oracle, NULL),
	    1);
	ATF_CHECK_EQ(f.x[30], 0x7777777777777777ULL);
	/*
	 * The stack pointer is written back by a pre-index access through it:
	 * STP X29, X30, [SP, #-16]!, the first instruction of a function.
	 */
	f.x[29] = 0x2929292929292929ULL;
	f.x[30] = 0x3030303030303030ULL;
	f.sp = arena_base + 64;
	f.far = arena_base + 48;
	f.elr = kernel_start + 8;
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xa9bf7bfd, 64, device_oracle, NULL),
	    1);
	ATF_CHECK_EQ(f.sp, arena_base + 48);
	ATF_CHECK_EQ(f.elr, kernel_start + 12);
	ATF_CHECK_EQ(af_mem_read(arena_base + 48, 8), 0x2929292929292929ULL);
	ATF_CHECK_EQ(af_mem_read(arena_base + 56, 8), 0x3030303030303030ULL);
	ATF_CHECK_EQ(f.x[29], 0x2929292929292929ULL);
	ATF_CHECK_EQ(f.x[30], 0x3030303030303030ULL);
}

/*
 * A prefetch with a pre or post index is not an instruction: the encoding
 * is unallocated, and the fixup does not emulate it, or write back the
 * base register.
 */
ATF_TC_WITHOUT_HEAD(weird_prefetch_with_writeback_is_unallocated);
ATF_TC_BODY(weird_prefetch_with_writeback_is_unallocated, tc)
{
	struct af_regs r, before;
	unsigned int mode;

	arena_setup();
	for (mode = 1; mode < 4; mode += 2) {
		memset(&r, 0, sizeof(r));
		r.x[1] = arena_base + 64;
		before = r;
		/* PRFM-class: size 3, opc 2, imm9 form with this mode. */
		ATF_CHECK_EQ(af_emulate(0xf8800020U | (mode << 10), &r,
		    arena_base + 64, 64, device_oracle, NULL), 0);
		ATF_CHECK(memcmp(&r, &before, sizeof(r)) == 0);
	}
}

/*
 * A prefetch cannot fault with an alignment fault: a fixup that is asked
 * about one whose address is not the faulting address is asked about
 * something that did not happen, and refuses it like every other access.
 */
ATF_TC_WITHOUT_HEAD(weird_prefetch_is_held_to_the_fault_address);
ATF_TC_BODY(weird_prefetch_is_held_to_the_fault_address, tc)
{
	struct af_regs r;

	arena_setup();
	memset(&r, 0, sizeof(r));
	r.x[1] = arena_base + 64;
	/* PRFM PLDL1KEEP, [X1]: the fault address is elsewhere. */
	ATF_CHECK_EQ(af_emulate(0xf9800020U, &r, arena_base + 512, 64,
	    device_oracle, NULL), 0);
}

/*
 * LDPSW sign-extends each 32-bit word to 64 bits: a word of 0x80000000
 * is 0xffffffff80000000 in the X register (checked on the hardware).
 */
ATF_TC_WITHOUT_HEAD(weird_ldpsw_sign_extends_to_64_bits);
ATF_TC_BODY(weird_ldpsw_sign_extends_to_64_bits, tc)
{
	struct af_regs r;

	arena_setup();
	memset(arena, 0, ARENA_SIZE);
	af_mem_write(arena_base + 8, 4, 0x80000000U);
	af_mem_write(arena_base + 12, 4, 0x00000001U);
	memset(&r, 0, sizeof(r));
	r.x[2] = arena_base + 8;
	/* LDPSW X0, X1, [X2, #0] */
	ATF_CHECK_EQ(af_emulate(0x69400440, &r, arena_base + 8, 64,
	    device_oracle, NULL), 1);
	ATF_CHECK_EQ(r.x[0], 0xffffffff80000000ULL);
	ATF_CHECK_EQ(r.x[1], 0x0000000000000001ULL);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_glue_edges);
	ATF_TP_ADD_TC(tp, weird_prefetch_with_writeback_is_unallocated);
	ATF_TP_ADD_TC(tp, weird_prefetch_is_held_to_the_fault_address);
	ATF_TP_ADD_TC(tp, weird_ldpsw_sign_extends_to_64_bits);
	return (atf_no_error());
}
