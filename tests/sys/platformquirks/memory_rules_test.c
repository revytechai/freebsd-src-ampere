/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the rules of the memory domain: the knob of the forced device
 * mappings (the platform wins, and the operator can ask for the mappings
 * where the platform does not need them) and the alignment fault fixup
 * (required where the platform needs it or the forced mappings are in
 * effect, and only asked for otherwise).
 */

#include <sys/param.h>

#include <string.h>

#include <sys/platform_quirks.h>

#include <atf-c.h>

/*
 * The knob of the forced mappings: the platform wins, and the operator can
 * ask for the mappings where the platform does not need them.
 */
ATF_TC_WITHOUT_HEAD(the_knob_of_the_forced_mappings);
ATF_TC_BODY(the_knob_of_the_forced_mappings, tc)
{

	/* The platform needs them: they are in effect, whatever the setting. */
	ATF_CHECK_EQ(platform_pcie_mappings_active_in(PQ_VALUE_AUTO,
	    PQ_PCIE_DEVICE_MAPPINGS), 1);
	ATF_CHECK_EQ(platform_pcie_mappings_active_in(PQ_VALUE_OFF,
	    PQ_PCIE_DEVICE_MAPPINGS), 1);
	/* Another platform: the setting decides. */
	ATF_CHECK_EQ(platform_pcie_mappings_active_in(PQ_VALUE_AUTO,
	    PQ_QUIRK_NONE), 0);
	ATF_CHECK_EQ(platform_pcie_mappings_active_in(PQ_VALUE_OFF,
	    PQ_QUIRK_NONE), 0);
	ATF_CHECK_EQ(platform_pcie_mappings_active_in(PQ_VALUE_ON,
	    PQ_QUIRK_NONE), 1);
}

/*
 * The alignment fault fixup: required where the platform needs it, or where
 * the forced device mappings are in effect; in effect where it is required,
 * or where it is asked for.
 */
ATF_TC_WITHOUT_HEAD(the_knob_of_the_fixup);
ATF_TC_BODY(the_knob_of_the_fixup, tc)
{

	/* The quirk of the platform: required, and in effect. */
	ATF_CHECK_EQ(platform_align_fixup_required_in(PQ_ALIGN_FIXUP, 0), 1);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_OFF,
	    PQ_ALIGN_FIXUP, 0), 1);
	/* The forced device mappings: required as well. */
	ATF_CHECK_EQ(platform_align_fixup_required_in(PQ_QUIRK_NONE, 1), 1);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_OFF,
	    PQ_QUIRK_NONE, 1), 1);
	/* Nothing needs it: the setting decides, and "off" is honoured. */
	ATF_CHECK_EQ(platform_align_fixup_required_in(PQ_QUIRK_NONE, 0), 0);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_AUTO,
	    PQ_QUIRK_NONE, 0), 0);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_OFF,
	    PQ_QUIRK_NONE, 0), 0);
	ATF_CHECK_EQ(platform_align_fixup_active_in(PQ_VALUE_ON,
	    PQ_QUIRK_NONE, 0), 1);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, the_knob_of_the_forced_mappings);
	ATF_TP_ADD_TC(tp, the_knob_of_the_fixup);
	return (atf_no_error());
}
