/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the values of machdep.pcie_device_mappings.enable: the list of
 * the accepted ones, and a value that is not on it (pcie_device_mappings.h).
 */

#include <sys/param.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <atf-c.h>

#include "pcie_device_mappings.h"

/* One accepted value and the word that names it, as the list spells them. */
static const struct {
	int		value;
	const char	*word;
} accepted[] = {
	{ ARM64_PCIE_ENABLE_AUTO, "auto" },
	{ ARM64_PCIE_ENABLE_OFF, "off" },
	{ ARM64_PCIE_ENABLE_ON, "on" },
};

/* Every accepted value is known. */
ATF_TC_WITHOUT_HEAD(accepted_values_are_known);
ATF_TC_BODY(accepted_values_are_known, tc)
{
	size_t i;

	for (i = 0; i < nitems(accepted); i++)
		ATF_CHECK_MSG(arm64_pcie_enable_known(accepted[i].value),
		    "%d is not known", accepted[i].value);
}

/* Nothing else is: not a neighbour of one, not the ends of the range. */
ATF_TC_WITHOUT_HEAD(other_values_are_not_known);
ATF_TC_BODY(other_values_are_not_known, tc)
{
	static const int other[] = { -3, -2, 2, 3, 7, 255, INT32_MIN,
	    INT32_MAX };
	size_t i;

	for (i = 0; i < nitems(other); i++)
		ATF_CHECK_MSG(!arm64_pcie_enable_known(other[i]),
		    "%d is known", other[i]);
}

/* The list that the sysctl shows names every accepted value with its word. */
ATF_TC_WITHOUT_HEAD(values_list_names_every_value);
ATF_TC_BODY(values_list_names_every_value, tc)
{
	char entry[32];
	size_t i;

	for (i = 0; i < nitems(accepted); i++) {
		snprintf(entry, sizeof(entry), "%d %s", accepted[i].value,
		    accepted[i].word);
		ATF_CHECK_MSG(strstr(ARM64_PCIE_ENABLE_VALUES, entry) != NULL,
		    "\"%s\" is not in \"%s\"", entry, ARM64_PCIE_ENABLE_VALUES);
	}
}

/* The list has no entry that is not an accepted value. */
ATF_TC_WITHOUT_HEAD(values_list_has_no_extra_entry);
ATF_TC_BODY(values_list_has_no_extra_entry, tc)
{
	char copy[128];
	char *entry, *rest;
	int value, n = 0;
	char word[16];

	ATF_REQUIRE(strlen(ARM64_PCIE_ENABLE_VALUES) < sizeof(copy));
	strlcpy(copy, ARM64_PCIE_ENABLE_VALUES, sizeof(copy));
	rest = copy;
	while ((entry = strsep(&rest, ",")) != NULL) {
		ATF_REQUIRE_EQ(sscanf(entry, " %d %15s", &value, word), 2);
		ATF_CHECK(arm64_pcie_enable_known(value));
		n++;
	}
	ATF_CHECK_EQ((size_t)n, nitems(accepted));
}

/* A value that is not on the list is reported, and taken for auto. */
ATF_TC_WITHOUT_HEAD(unknown_value_is_reported);
ATF_TC_BODY(unknown_value_is_reported, tc)
{
	static const int other[] = { -2, 2, 7, INT32_MIN, INT32_MAX };
	struct arm64_pcie_resolved r;
	size_t i;

	for (i = 0; i < nitems(other); i++) {
		r = arm64_pcie_device_mappings_resolve(false, other[i]);
		ATF_CHECK_MSG(r.unknown, "%d was not reported", other[i]);
		ATF_CHECK(!r.active && !r.refused);
		r = arm64_pcie_device_mappings_resolve(true, other[i]);
		ATF_CHECK_MSG(r.unknown, "%d was not reported", other[i]);
		ATF_CHECK(r.active && !r.refused);
	}
}

/*
 * The knob is written back with the value in effect: auto for a value that is
 * not on the list, so that the sysctl reads what the machine does.
 */
ATF_TC_WITHOUT_HEAD(unknown_value_is_written_back_as_auto);
ATF_TC_BODY(unknown_value_is_written_back_as_auto, tc)
{
	static const int other[] = { -2, 2, 7, INT32_MIN, INT32_MAX };
	struct arm64_pcie_resolved r;
	size_t i;
	int detected;

	for (detected = 0; detected < 2; detected++)
		for (i = 0; i < nitems(other); i++) {
			r = arm64_pcie_device_mappings_resolve(detected != 0,
			    other[i]);
			ATF_CHECK_MSG(r.enable == ARM64_PCIE_ENABLE_AUTO,
			    "%d is written back as %d", other[i], r.enable);
		}
}

/* Off that is refused leaves the mappings on: the knob reads on. */
ATF_TC_WITHOUT_HEAD(refused_off_is_written_back_as_on);
ATF_TC_BODY(refused_off_is_written_back_as_on, tc)
{
	struct arm64_pcie_resolved r;

	r = arm64_pcie_device_mappings_resolve(true, ARM64_PCIE_ENABLE_OFF);
	ATF_REQUIRE(r.refused && r.active);
	ATF_CHECK_EQ(r.enable, ARM64_PCIE_ENABLE_ON);
	/* Where nothing claims the machine, off is off. */
	r = arm64_pcie_device_mappings_resolve(false, ARM64_PCIE_ENABLE_OFF);
	ATF_CHECK(!r.refused && !r.active);
	ATF_CHECK_EQ(r.enable, ARM64_PCIE_ENABLE_OFF);
}

/* A value that is on the list is written back as it is. */
ATF_TC_WITHOUT_HEAD(known_value_is_written_back_as_it_is);
ATF_TC_BODY(known_value_is_written_back_as_it_is, tc)
{
	struct arm64_pcie_resolved r;
	size_t i;
	int detected;

	for (detected = 0; detected < 2; detected++)
		for (i = 0; i < nitems(accepted); i++) {
			r = arm64_pcie_device_mappings_resolve(detected != 0,
			    accepted[i].value);
			if (r.refused)
				continue;	/* has its own case above */
			ATF_CHECK_MSG(r.enable == accepted[i].value,
			    "%d is written back as %d", accepted[i].value,
			    r.enable);
		}
}

/* A value that is on the list is never reported. */
ATF_TC_WITHOUT_HEAD(known_value_is_not_reported);
ATF_TC_BODY(known_value_is_not_reported, tc)
{
	struct arm64_pcie_resolved r;
	size_t i;
	int detected;

	for (detected = 0; detected < 2; detected++)
		for (i = 0; i < nitems(accepted); i++) {
			r = arm64_pcie_device_mappings_resolve(detected != 0,
			    accepted[i].value);
			ATF_CHECK_MSG(!r.unknown, "%d was reported",
			    accepted[i].value);
		}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, accepted_values_are_known);
	ATF_TP_ADD_TC(tp, other_values_are_not_known);
	ATF_TP_ADD_TC(tp, values_list_names_every_value);
	ATF_TP_ADD_TC(tp, values_list_has_no_extra_entry);
	ATF_TP_ADD_TC(tp, unknown_value_is_reported);
	ATF_TP_ADD_TC(tp, unknown_value_is_written_back_as_auto);
	ATF_TP_ADD_TC(tp, refused_off_is_written_back_as_on);
	ATF_TP_ADD_TC(tp, known_value_is_written_back_as_it_is);
	ATF_TP_ADD_TC(tp, known_value_is_not_reported);
	return (atf_no_error());
}
