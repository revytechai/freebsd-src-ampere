/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for what the emulator of the alignment fault fixup refuses: an access
 * that runs off the device or across a page, atomics, exclusives, vectors,
 * other forms, a fault address that does not match, and memory that is not
 * Device.
 */

#include <sys/param.h>

#include <errno.h>
#include <string.h>

#include "align_fixup_emul.h"
#include <sys/platform_quirks.h>

#include <atf-c.h>

#include "align_fixup_model.h"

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

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, refuse_runs_off_device);
	ATF_TP_ADD_TC(tp, refuse_page_boundary);
	ATF_TP_ADD_TC(tp, refuse_atomics);
	ATF_TP_ADD_TC(tp, refuse_exclusives);
	ATF_TP_ADD_TC(tp, refuse_vector);
	ATF_TP_ADD_TC(tp, refuse_other_forms);
	ATF_TP_ADD_TC(tp, refuse_far_mismatch);
	ATF_TP_ADD_TC(tp, refuse_not_device);
	return (atf_no_error());
}
