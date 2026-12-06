/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the decision of the forced device mappings: the first mapping
 * gets the state, off is refused where the platform needs the mappings, the
 * fixup follows them, and the state does not change under a driver.
 */

#include <sys/param.h>

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <linux/pcie_mappings.h>
#include <sys/platform_quirks.h>

#include <atf-c.h>

#include "fixtures.h"
#include "fixtures/fixture_memory.h"

#include "pcie_mappings_model.h"

/*
 * The case that was wrong: a driver that maps a BAR from the loader,
 * before anything else asked.  The mapping decides, and gets the forced
 * mappings.
 */
ATF_TC_WITHOUT_HEAD(the_first_mapping_gets_the_forced_mappings);
ATF_TC_BODY(the_first_mapping_gets_the_forced_mappings, tc)
{
	struct model m;

	/* A device tree boot with "on": the first mapping is covered. */
	model_init(&m, 0, PQ_LOOKUP_ABSENT, 0);
	m.mappings_setting = PQ_VALUE_ON;
	ATF_CHECK_EQ(model_ioremap_wc_attr(&m), DEV);

	/* A device tree boot without it: the mapping is stock. */
	model_init(&m, 0, PQ_LOOKUP_ABSENT, 0);
	ATF_CHECK_EQ(model_ioremap_wc_attr(&m), WC);

	/* An ACPI boot, the platform matched: decided by the report. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.publications, 1);
	ATF_CHECK((m.pq.flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK_EQ(model_ioremap_wc_attr(&m), DEV);

	/* Another platform: the mappings are stock. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(model_ioremap_wc_attr(&m), WC);
}

/*
 * The knob of the forced mappings: the platform wins.  Where the quirk is
 * in effect, "off" is refused, and the mappings are forced anyway.
 */
ATF_TC_WITHOUT_HEAD(off_is_refused_where_the_platform_needs_it);
ATF_TC_BODY(off_is_refused_where_the_platform_needs_it, tc)
{
	struct model m;

	/* The platform needs the forced mappings. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	model_acpi_tables(&m, 1);
	ATF_CHECK((m.pq.flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK_EQ(model_mappings_active(&m), 1);
	ATF_CHECK_EQ(platform_knob_off_refused(PQ_VALUE_OFF, m.pq.flags,
	    PQ_PCIE_DEVICE_MAPPINGS), 1);

	/* Another platform: "off" is honoured. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(model_mappings_active(&m), 0);
	ATF_CHECK_EQ(platform_knob_off_refused(PQ_VALUE_OFF, m.pq.flags,
	    PQ_PCIE_DEVICE_MAPPINGS), 0);
}

/*
 * The alignment fault fixup follows the forced device mappings: a Device
 * mapping faults without it, so it cannot be turned off while they are in
 * effect.
 */
ATF_TC_WITHOUT_HEAD(the_fixup_follows_the_forced_mappings);
ATF_TC_BODY(the_fixup_follows_the_forced_mappings, tc)
{
	struct model m;

	/* The quirk of the fixup: on. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	model_acpi_tables(&m, 1);
	ATF_CHECK((m.pq.flags & PQ_ALIGN_FIXUP) != 0);
	ATF_CHECK_EQ(model_fixup_active(&m), 1);
	ATF_CHECK_EQ(model_fixup_required(&m), 1);

	/* Another platform: the fixup follows the setting. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(model_fixup_active(&m), 0);
	ATF_CHECK_EQ(model_fixup_required(&m), 0);
	m.fixup_setting = PQ_VALUE_ON;
	ATF_CHECK_EQ(model_fixup_active(&m), 1);
	/* Asked for, not needed: it can be turned off again. */
	m.fixup_setting = PQ_VALUE_OFF;
	ATF_CHECK_EQ(model_fixup_active(&m), 0);
	ATF_CHECK_EQ(model_fixup_required(&m), 0);
}

/*
 * The forced mappings of the operator, without the quirk of the platform:
 * the fixup is needed anyway, because a Device mapping faults without it.
 */
ATF_TC_WITHOUT_HEAD(the_fixup_is_required_by_the_forced_mappings);
ATF_TC_BODY(the_fixup_is_required_by_the_forced_mappings, tc)
{
	struct model m;

	/* No quirk at all: the operator asks for the mappings. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	model_acpi_tables(&m, 1);
	m.mappings_setting = PQ_VALUE_ON;
	ATF_CHECK_EQ(model_mappings_active(&m), 1);
	/* The fixup follows them, whatever its own setting says. */
	ATF_CHECK_EQ(model_fixup_active(&m), 1);
	ATF_CHECK_EQ(model_fixup_required(&m), 1);
	/* And it cannot be turned off. */
	m.fixup_setting = PQ_VALUE_OFF;
	ATF_CHECK_EQ(model_fixup_active(&m), 1);
	ATF_CHECK_EQ(model_fixup_required(&m), 1);
}

/*
 * The state does not change under a driver that has already mapped.  The
 * mapping path asks the registry for the state, and takes the provisional
 * answer when the platform is not known yet; the answer is remembered, so
 * that the report of the nexus does not change the mappings of the
 * drivers that are already running.
 */
ATF_TC_WITHOUT_HEAD(the_state_does_not_change_under_a_driver);
ATF_TC_BODY(the_state_does_not_change_under_a_driver, tc)
{
	struct model m;
	int before;

	/* An ACPI boot that has not reported yet: another machine. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	ATF_CHECK(!DECIDED(&m));
	/* The first mapping asks: the state is the provisional one. */
	before = model_mappings_active(&m);
	ATF_CHECK_EQ(before, 1);
	/* The report says that no row matched: the state is the same. */
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.publications, 1);
	ATF_CHECK_EQ(model_mappings_active(&m), before);
	ATF_CHECK_EQ(model_ioremap_wc_attr(&m), DEV);
}

/*
 * Before the decision nothing is required: a loader tunable of "off" is
 * accepted, and the platform has its say afterwards.
 */
ATF_TC_WITHOUT_HEAD(nothing_is_required_before_the_decision);
ATF_TC_BODY(nothing_is_required_before_the_decision, tc)
{
	struct model m;

	/* An ACPI boot that has not reported yet. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	ATF_CHECK(!DECIDED(&m));
	ATF_CHECK_EQ(model_fixup_required(&m), 0);
	ATF_CHECK_EQ(model_mappings_decided(&m), 0);
	ATF_CHECK_EQ(model_decided(&m), 0);

	/* The report decides: now the platform needs the fixup. */
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(model_decided(&m), 1);
	ATF_CHECK_EQ(model_fixup_required(&m), 1);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, the_first_mapping_gets_the_forced_mappings);
	ATF_TP_ADD_TC(tp, off_is_refused_where_the_platform_needs_it);
	ATF_TP_ADD_TC(tp, the_fixup_follows_the_forced_mappings);
	ATF_TP_ADD_TC(tp, the_fixup_is_required_by_the_forced_mappings);
	ATF_TP_ADD_TC(tp, the_state_does_not_change_under_a_driver);
	ATF_TP_ADD_TC(tp, nothing_is_required_before_the_decision);
	return (atf_no_error());
}
