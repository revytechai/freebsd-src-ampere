/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the rules of the production path of the alignment fault fixup: the
 * fixup and the quirks, the fixup that is only asked for, the production rules
 * and the glue that steps over the instruction.
 */

#include <sys/param.h>

#include <errno.h>
#include <string.h>

#include "align_fixup_emul.h"
#include <sys/platform_quirks.h>

#include <atf-c.h>

#include "align_fixup_model.h"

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

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, the_fixup_and_the_quirks);
	ATF_TP_ADD_TC(tp, the_fixup_that_is_only_asked_for);
	ATF_TP_ADD_TC(tp, the_production_rules);
	ATF_TP_ADD_TC(tp, the_production_glue);
	return (atf_no_error());
}
