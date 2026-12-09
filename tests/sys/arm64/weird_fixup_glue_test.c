/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the glue of the alignment fault fixup: its edges, the
 * prefetch with write-back, the prefetch that is refused, and the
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

	/*
	 * The program counter: one byte before the kernel, at it, after it.  A
	 * pc below the kernel is refused as not in the kernel, whatever its
	 * alignment; a pc in the kernel that is not a multiple of four is
	 * refused as not aligned.
	 */
	ATF_CHECK_EQ(af_kern_pc_why(kernel_start - 1, kernel_start),
	    AF_REFUSE_PC);
	ATF_CHECK_EQ(af_kern_pc_why(kernel_start - 4, kernel_start),
	    AF_REFUSE_PC);
	ATF_CHECK_EQ(af_kern_pc_why(kernel_start, kernel_start), AF_REFUSE_NONE);
	ATF_CHECK_EQ(af_kern_pc_why(kernel_start + 1, kernel_start),
	    AF_REFUSE_PC_ALIGN);
	ATF_CHECK_EQ(af_kern_pc_why(kernel_start + 2, kernel_start),
	    AF_REFUSE_PC_ALIGN);
	ATF_CHECK_EQ(af_kern_pc_why(kernel_start + 3, kernel_start),
	    AF_REFUSE_PC_ALIGN);
	ATF_CHECK_EQ(af_kern_pc_why(kernel_start + 4, kernel_start),
	    AF_REFUSE_NONE);
	ATF_CHECK_EQ(af_kern_pc_why(UINT64_MAX - 3, kernel_start),
	    AF_REFUSE_NONE);
	ATF_CHECK_EQ(af_kern_pc_why(UINT64_MAX, kernel_start),
	    AF_REFUSE_PC_ALIGN);
	ATF_CHECK_EQ(af_kern_pc_why(0, kernel_start), AF_REFUSE_PC);
	/* A kernel that starts at zero: everything aligned is the kernel. */
	ATF_CHECK_EQ(af_kern_pc_why(0, 0), AF_REFUSE_NONE);
	ATF_CHECK_EQ(af_kern_pc_why(2, 0), AF_REFUSE_PC_ALIGN);
	/* The step wraps around the address space and stays four bytes. */
	elr = UINT64_MAX - 3;
	af_fixup_step(&elr);
	ATF_CHECK_EQ(elr, 0);

	/* A refused fault changes nothing, whatever the registers are. */
	arena_setup();
	memset(&f, 0, sizeof(f));
	for (i = 0; i < 31; i++)
		f.regs.x[i] = 0x1111111100000000ULL + i;
	f.regs.sp = 0x2222;
	f.elr = kernel_start + 8;
	f.far = arena_base;
	before = f;
	/* LDXR X0, [X1]: an exclusive is never emulated. */
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xc85f7c20, 64, isdev,
	    &arena_model, NULL), 0);
	ATF_CHECK(memcmp(&f, &before, sizeof(f)) == 0);
	/* An accepted one steps the program counter by four, no more. */
	memset(arena, 0x5a, ARENA_SIZE);
	f.regs.x[1] = arena_base + 8;
	f.far = arena_base + 8;
	before = f;
	/* LDR X0, [X1] */
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xf9400020, 64, isdev,
	    &arena_model, NULL), 1);
	ATF_CHECK_EQ(f.elr, before.elr + 4);
	ATF_CHECK_EQ(f.regs.x[0], 0x5a5a5a5a5a5a5a5aULL);
	for (i = 1; i < 31; i++)
		ATF_CHECK_EQ(f.regs.x[i], before.regs.x[i]);
	ATF_CHECK_EQ(f.regs.sp, before.regs.sp);

	/* The link register is a register: LDR X30, [X1] loads it. */
	memset(arena, 0x77, ARENA_SIZE);
	f.far = f.regs.x[1] = arena_base + 16;
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xf940003e, 64, isdev,
	    &arena_model, NULL), 1);
	ATF_CHECK_EQ(f.regs.x[30], 0x7777777777777777ULL);
	/*
	 * The stack pointer is written back by a pre-index access through it:
	 * STP X29, X30, [SP, #-16]!, the first instruction of a function.
	 */
	f.regs.x[29] = 0x2929292929292929ULL;
	f.regs.x[30] = 0x3030303030303030ULL;
	f.regs.sp = arena_base + 64;
	f.far = arena_base + 48;
	f.elr = kernel_start + 8;
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xa9bf7bfd, 64, isdev,
	    &arena_model, NULL), 1);
	ATF_CHECK_EQ(f.regs.sp, arena_base + 48);
	ATF_CHECK_EQ(f.elr, kernel_start + 12);
	ATF_CHECK_EQ(af_mem_read(arena_base + 48, 8), 0x2929292929292929ULL);
	ATF_CHECK_EQ(af_mem_read(arena_base + 56, 8), 0x3030303030303030ULL);
	ATF_CHECK_EQ(f.regs.x[29], 0x2929292929292929ULL);
	ATF_CHECK_EQ(f.regs.x[30], 0x3030303030303030ULL);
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
		    arena_base + 64, 64, isdev, &arena_model, NULL), 0);
		ATF_CHECK(memcmp(&r, &before, sizeof(r)) == 0);
	}
}

/*
 * A prefetch cannot fault with an alignment fault: a fixup that is asked about
 * one is asked about something that did not happen, and refuses it, whether the
 * fault address is the prefetch address or elsewhere.
 */
ATF_TC_WITHOUT_HEAD(weird_prefetch_is_refused);
ATF_TC_BODY(weird_prefetch_is_refused, tc)
{
	enum af_refusal why;
	struct af_regs r;

	arena_setup();
	memset(&r, 0, sizeof(r));
	r.x[1] = arena_base + 64;
	/* PRFM PLDL1KEEP, [X1]: the fault address is the address. */
	ATF_CHECK_EQ(af_emulate(0xf9800020U, &r, arena_base + 64, 64,
	    isdev, &arena_model, &why), 0);
	ATF_CHECK_EQ(why, AF_REFUSE_PREFETCH);
	/* The fault address is elsewhere. */
	ATF_CHECK_EQ(af_emulate(0xf9800020U, &r, arena_base + 512, 64,
	    isdev, &arena_model, &why), 0);
	ATF_CHECK_EQ(why, AF_REFUSE_PREFETCH);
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
	    isdev, &arena_model, NULL), 1);
	ATF_CHECK_EQ(r.x[0], 0xffffffff80000000ULL);
	ATF_CHECK_EQ(r.x[1], 0x0000000000000001ULL);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_glue_edges);
	ATF_TP_ADD_TC(tp, weird_prefetch_with_writeback_is_unallocated);
	ATF_TP_ADD_TC(tp, weird_prefetch_is_refused);
	ATF_TP_ADD_TC(tp, weird_ldpsw_sign_extends_to_64_bits);
	return (atf_no_error());
}
