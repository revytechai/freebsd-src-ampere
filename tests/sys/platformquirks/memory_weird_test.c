/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the settings of the knobs of the memory domain: a setting
 * that is no word of the table (a number a debugger or a bad write left in
 * the variable) is neither on nor off nor automatic: it activates nothing
 * and refuses nothing.  The words of a knob in general are tried with the
 * weird tests of the words.
 */

#include <sys/param.h>

#include <limits.h>

#include <sys/platform_quirks.h>

#include "weird_common.h"

/*
 * A setting that is no word of the table (a number a debugger or a bad
 * write left in the variable) is neither on nor off nor automatic: it
 * activates nothing and refuses nothing.  Every setting near the words, the
 * extremes, every set of flags, and a mapping state of any non-zero value.
 */
ATF_TC_WITHOUT_HEAD(weird_nonsense_settings);
ATF_TC_BODY(weird_nonsense_settings, tc)
{
	static const int settings[] = { PQ_VALUE_AUTO, PQ_VALUE_OFF,
	    PQ_VALUE_ON, PQ_VALUE_ON + 1, PQ_VALUE_AUTO - 1, 2, -2, 42,
	    INT_MAX, INT_MIN };
	static const int mapped[] = { 0, 1, 2, -1, INT_MAX, INT_MIN };
	unsigned int flags;
	u_int s, f, m;
	int expect;

	for (s = 0; s < nitems(settings); s++) {
		for (f = 0; f < 8; f++) {
			flags = f;
			ATF_CHECK_EQ(platform_pcie_mappings_active_in(
			    settings[s], flags),
			    (flags & PQ_PCIE_DEVICE_MAPPINGS) != 0 ||
			    settings[s] == PQ_VALUE_ON);
			for (m = 0; m < nitems(mapped); m++) {
				expect = (flags & PQ_ALIGN_FIXUP) != 0 ||
				    mapped[m] != 0;
				ATF_CHECK_EQ(platform_align_fixup_required_in(
				    flags, mapped[m]) != 0, expect);
				ATF_CHECK_EQ(platform_align_fixup_active_in(
				    settings[s], flags, mapped[m]) != 0,
				    expect || settings[s] == PQ_VALUE_ON);
			}
		}
	}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_nonsense_settings);
	return (atf_no_error());
}
