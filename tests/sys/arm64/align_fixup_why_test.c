/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the reason the emulator of the alignment fault fixup gives when it
 * declines an access: each check says its own word, an emulated access says
 * none, and the reason is optional.
 */

#include <sys/param.h>

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "align_fixup_emul.h"

#include <atf-c.h>

#include "align_fixup_model.h"
#include "man_extract.inc"

/* LDR X0,[X1]: a plain load, the base of most of the cases below. */
#define	INSN_LDR_X0_X1		0xf9400020U
/* LDR X19,[X1]: a load into a register that the exception return keeps. */
#define	INSN_LDR_X19_X1		0xf9400033U
/* LDTR X0,[X1]: the unprivileged load, which has no emulation. */
#define	INSN_LDTR_X0_X1		0xf8400820U
/* PRFM PLDL1KEEP,[X1]: a prefetch. */
#define	INSN_PRFM_X1		0xf9800020U
/* LDXR X0,[X1]: an exclusive load, a class that is not emulated. */
#define	INSN_LDXR_X0_X1		0xc85f7c20U
/* DC ZVA,X3 */
#define	INSN_DC_ZVA_X3		0xd50b7423U
/* The block size of the cases, in bytes, and the address that leaves it. */
#define	ZVA_BLOCK		64
#define	NOT_A_BLOCK		0

static enum af_refusal
why_of(uint32_t insn, struct af_regs *r, uint64_t far, uint64_t zva)
{
	enum af_refusal why = AF_REFUSE_COUNT;

	ATF_CHECK_EQ(af_emulate(insn, r, far, zva, isdev, NULL, &why), 0);
	return (why);
}

/* Every check that can refuse an access says its own reason. */
ATF_TC_WITHOUT_HEAD(why_each_check_says_its_own);
ATF_TC_BODY(why_each_check_says_its_own, tc)
{
	struct af_regs r;
	uint64_t addr = (uintptr_t)buf + 8;

	regs_init(&r);
	r.x[1] = addr;
	ATF_CHECK_EQ(why_of(INSN_LDXR_X0_X1, &r, addr, ZVA_BLOCK),
	    AF_REFUSE_CLASS);
	ATF_CHECK_EQ(why_of(INSN_LDTR_X0_X1, &r, addr, ZVA_BLOCK),
	    AF_REFUSE_FORM);
	ATF_CHECK_EQ(why_of(INSN_PRFM_X1, &r, addr, ZVA_BLOCK),
	    AF_REFUSE_PREFETCH);
	ATF_CHECK_EQ(why_of(INSN_LDR_X19_X1, &r, addr, ZVA_BLOCK),
	    AF_REFUSE_KEPT_REGISTER);
	/* The fault address is in the next dword, not in the access. */
	ATF_CHECK_EQ(why_of(INSN_LDR_X0_X1, &r, addr + sizeof(uint64_t),
	    ZVA_BLOCK), AF_REFUSE_FAULT_ADDRESS);
	/* The last byte of the access is past the end of the address space. */
	r.x[1] = UINT64_MAX - 3;
	ATF_CHECK_EQ(why_of(INSN_LDR_X0_X1, &r, UINT64_MAX - 3, ZVA_BLOCK),
	    AF_REFUSE_WRAP);
	/* The memory is not Device memory. */
	r.x[1] = addr;
	dev_default.answer = 0;
	ATF_CHECK_EQ(why_of(INSN_LDR_X0_X1, &r, addr, ZVA_BLOCK),
	    AF_REFUSE_NOT_BULK_DEVICE);
	dev_default.answer = 1;
	/* DC ZVA with no block size. */
	r.x[3] = addr;
	ATF_CHECK_EQ(why_of(INSN_DC_ZVA_X3, &r, addr, NOT_A_BLOCK),
	    AF_REFUSE_ZVA_BLOCK);
}

/* An access that was emulated says none, and the reason is optional. */
ATF_TC_WITHOUT_HEAD(why_none_when_emulated);
ATF_TC_BODY(why_none_when_emulated, tc)
{
	enum af_refusal why = AF_REFUSE_COUNT;
	struct af_regs r;
	uint64_t addr = (uintptr_t)buf + 8;

	memset(buf, 0x5a, sizeof(buf));
	regs_init(&r);
	r.x[1] = addr;
	ATF_CHECK_EQ(af_emulate(INSN_LDR_X0_X1, &r, addr, ZVA_BLOCK, isdev,
	    NULL, &why), 1);
	ATF_CHECK_EQ(why, AF_REFUSE_NONE);
	/* No reason asked for: refused and emulated both work. */
	ATF_CHECK_EQ(af_emulate(INSN_LDR_X0_X1, &r, addr, ZVA_BLOCK, isdev,
	    NULL, NULL), 1);
	ATF_CHECK_EQ(af_emulate(INSN_LDXR_X0_X1, &r, addr, ZVA_BLOCK, isdev,
	    NULL, NULL), 0);
}

/* The reason of a faulting access that was refused comes out of the fixup. */
ATF_TC_WITHOUT_HEAD(why_comes_out_of_the_fixup);
ATF_TC_BODY(why_comes_out_of_the_fixup, tc)
{
	enum af_refusal why = AF_REFUSE_NONE;
	struct af_fault f;

	memset(&f, 0, sizeof(f));
	f.regs.x[1] = (uintptr_t)buf + 8;
	f.far = f.regs.x[1];
	ATF_CHECK_EQ(af_fixup_fault(&f, INSN_LDXR_X0_X1, ZVA_BLOCK, isdev,
	    NULL, &why), 0);
	ATF_CHECK_EQ(why, AF_REFUSE_CLASS);
}

/* Every reason has words of its own, and the words say what was refused. */
ATF_TC_WITHOUT_HEAD(why_words_are_distinct);
ATF_TC_BODY(why_words_are_distinct, tc)
{
	int i, j;

	for (i = AF_REFUSE_NONE; i < AF_REFUSE_COUNT; i++) {
		ATF_CHECK_MSG(strlen(af_refusal_text(i)) > 0,
		    "reason %d has no words", i);
		for (j = i + 1; j < AF_REFUSE_COUNT; j++)
			ATF_CHECK_MSG(strcmp(af_refusal_text(i),
			    af_refusal_text(j)) != 0,
			    "reasons %d and %d say the same", i, j);
	}
	/* A value that is not a reason still has words. */
	ATF_CHECK(strlen(af_refusal_text(AF_REFUSE_COUNT)) > 0);
	ATF_CHECK(strlen(af_refusal_text((enum af_refusal)-1)) > 0);
}

/*
 * The words of the console are the words of the manual: the reasons that
 * decline an access, in the order of the enum, are the items of the list of
 * pcie_device_mappings(4), one for one, and the list has no other item.  The
 * list is read out of the page, by name, at build time.
 */
ATF_TC_WITHOUT_HEAD(why_words_are_the_manual_list);
ATF_TC_BODY(why_words_are_the_manual_list, tc)
{
	int i;

	ATF_REQUIRE_EQ(nitems(man_refusal_words),
	    (size_t)(AF_REFUSE_COUNT - AF_REFUSE_NONE - 1));
	for (i = AF_REFUSE_NONE + 1; i < AF_REFUSE_COUNT; i++)
		ATF_CHECK_STREQ_MSG(af_refusal_text(i),
		    man_refusal_words[i - AF_REFUSE_NONE - 1],
		    "reason %d is not item %d of the list of the manual", i,
		    i - AF_REFUSE_NONE);
}

/* The declined line is the one that the manual shows as its example. */
ATF_TC_WITHOUT_HEAD(why_declined_line_is_the_manual_example);
ATF_TC_BODY(why_declined_line_is_the_manual_example, tc)
{
	char line[256];

	/* The addresses of the example of the manual. */
	snprintf(line, sizeof(line), AF_DECLINED_FMT,
	    (uintmax_t)UINT64_C(0xffff000123456789),
	    (uintmax_t)UINT64_C(0xffff0000004a1b2c),
	    af_refusal_text(AF_REFUSE_NOT_BULK_DEVICE));
	ATF_CHECK_STREQ(line, MAN_DECLINED_EXAMPLE "\n");
	/* The words of the check that this change renamed, pinned verbatim. */
	ATF_CHECK_STREQ(af_refusal_text(AF_REFUSE_NOT_BULK_DEVICE),
	    "part of the access is not a Device mapping of a bulk window");
}

/* The start of the kernel of the cases, and a program counter inside it. */
#define	KERNEL_START		UINT64_C(0xffff000000000000)
#define	INSN_BYTES		4

/*
 * The checks of the program counter refuse with the reason of their own: one
 * below the kernel is not at a kernel address, whatever its alignment; one in
 * the kernel that is not a multiple of four is not aligned; any other is
 * accepted, at the first instruction and at the next one.
 */
ATF_TC_WITHOUT_HEAD(why_pc_checks_refuse_with_their_own_reason);
ATF_TC_BODY(why_pc_checks_refuse_with_their_own_reason, tc)
{

	ATF_CHECK_EQ(af_kern_pc_why(0, KERNEL_START), AF_REFUSE_PC);
	ATF_CHECK_EQ(af_kern_pc_why(KERNEL_START - INSN_BYTES, KERNEL_START),
	    AF_REFUSE_PC);
	/* Below the kernel and not aligned: it is not at a kernel address. */
	ATF_CHECK_EQ(af_kern_pc_why(KERNEL_START - 1, KERNEL_START),
	    AF_REFUSE_PC);
	ATF_CHECK_EQ(af_kern_pc_why(KERNEL_START + 1, KERNEL_START),
	    AF_REFUSE_PC_ALIGN);
	ATF_CHECK_EQ(af_kern_pc_why(KERNEL_START + 2, KERNEL_START),
	    AF_REFUSE_PC_ALIGN);
	ATF_CHECK_EQ(af_kern_pc_why(KERNEL_START + INSN_BYTES + 3,
	    KERNEL_START), AF_REFUSE_PC_ALIGN);
	ATF_CHECK_EQ(af_kern_pc_why(KERNEL_START, KERNEL_START),
	    AF_REFUSE_NONE);
	ATF_CHECK_EQ(af_kern_pc_why(KERNEL_START + INSN_BYTES, KERNEL_START),
	    AF_REFUSE_NONE);
}

/*
 * A program counter that is not a multiple of four is not "not at a kernel
 * address": the words of each reason say what is wrong with the address.
 */
ATF_TC_WITHOUT_HEAD(why_pc_words_say_what_is_wrong);
ATF_TC_BODY(why_pc_words_say_what_is_wrong, tc)
{

	ATF_CHECK(strstr(af_refusal_text(AF_REFUSE_PC), "kernel address") !=
	    NULL);
	ATF_CHECK(strstr(af_refusal_text(AF_REFUSE_PC), "aligned") == NULL);
	ATF_CHECK(strstr(af_refusal_text(AF_REFUSE_PC_ALIGN), "not aligned") !=
	    NULL);
	ATF_CHECK(strstr(af_refusal_text(AF_REFUSE_PC_ALIGN),
	    "kernel address") == NULL);
}

/* A rate of no lines a second would say nothing, and 0 would be silent. */
ATF_TC_WITHOUT_HEAD(why_rate_is_positive);
ATF_TC_BODY(why_rate_is_positive, tc)
{

	ATF_CHECK(AF_DECLINED_LINES_PER_SECOND > 0);
}

/*
 * dczva_line_size of the kernel is a size in bytes (sizeof(int) shifted by the
 * block size field of DCZID_EL0), or 0 where DC ZVA is prohibited: the block
 * the emulator zeroes is that many bytes and no more.
 */
ATF_TC_WITHOUT_HEAD(zva_block_is_in_bytes);
ATF_TC_BODY(zva_block_is_in_bytes, tc)
{
	struct af_regs r;
	size_t i, block;

	ATF_CHECK_EQ(af_zva_block_bytes(ZVA_BLOCK), ZVA_BLOCK);
	ATF_CHECK_EQ(af_zva_block_bytes(0), 0);
	ATF_CHECK_EQ(af_zva_block_bytes(-1), 0);
	block = af_zva_block_bytes(ZVA_BLOCK);
	memset(buf, 0xff, sizeof(buf));
	regs_init(&r);
	r.x[3] = (uintptr_t)buf + ZVA_BLOCK + 3;
	ATF_CHECK_EQ(af_emulate(INSN_DC_ZVA_X3, &r, (uintptr_t)buf + ZVA_BLOCK,
	    block, isdev, NULL, NULL), 1);
	for (i = 0; i < sizeof(buf); i++)
		ATF_CHECK_EQ_MSG(buf[i], i >= ZVA_BLOCK &&
		    i < ZVA_BLOCK + block ? 0 : 0xff, "byte %zu", i);
}

/* The register file is the 31 registers and the stack pointer, no zero slot. */
ATF_TC_WITHOUT_HEAD(regs_have_no_zero_slot);
ATF_TC_BODY(regs_have_no_zero_slot, tc)
{
	struct af_regs r;

	ATF_CHECK_EQ(sizeof(r.x) / sizeof(r.x[0]), (size_t)AF_NREG);
	ATF_CHECK_EQ(sizeof(r), (AF_NREG + 1) * sizeof(uint64_t));
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, why_each_check_says_its_own);
	ATF_TP_ADD_TC(tp, why_none_when_emulated);
	ATF_TP_ADD_TC(tp, why_comes_out_of_the_fixup);
	ATF_TP_ADD_TC(tp, why_words_are_distinct);
	ATF_TP_ADD_TC(tp, why_words_are_the_manual_list);
	ATF_TP_ADD_TC(tp, why_declined_line_is_the_manual_example);
	ATF_TP_ADD_TC(tp, why_pc_checks_refuse_with_their_own_reason);
	ATF_TP_ADD_TC(tp, why_pc_words_say_what_is_wrong);
	ATF_TP_ADD_TC(tp, why_rate_is_positive);
	ATF_TP_ADD_TC(tp, zva_block_is_in_bytes);
	ATF_TP_ADD_TC(tp, regs_have_no_zero_slot);
	return (atf_no_error());
}
