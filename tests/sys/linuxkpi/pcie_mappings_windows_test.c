/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the device windows of the forced device mappings: they come from
 * the row of the platform, the lookup carries them, and a platform whose
 * windows are not known takes every range but RAM for one.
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
 * The device windows are a property of the row of the platform: the
 * decision carries those of the row that matched, a peek says nothing
 * before the decision (every range that is not RAM), and a platform that
 * was not told apart has none.
 */
ATF_TC_WITHOUT_HEAD(the_windows_come_from_the_row);
ATF_TC_BODY(the_windows_come_from_the_row, tc)
{
	const struct platform_window *w;
	struct model m;
	size_t n;

	/* The row of the registry carries them. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	w = platform_quirks_peek_windows(&m.pq, &n);
	ATF_CHECK_EQ(w, NULL);
	ATF_CHECK_EQ(n, 0);
	model_acpi_tables(&m, 1);
	ATF_REQUIRE(DECIDED(&m));
	w = platform_quirks_peek_windows(&m.pq, &n);
	ATF_REQUIRE(w != NULL);
	ATF_REQUIRE_EQ(n, NFIXTURE_WINDOWS);
	ATF_CHECK_EQ(w[0].start, 0);
	ATF_CHECK_EQ(w[0].end, FIXTURE_WINDOW_LOW_END);
	ATF_CHECK_EQ(w[1].start, FIXTURE_WINDOW_HIGH0_START);
	ATF_CHECK_EQ(w[1].end, FIXTURE_WINDOW_HIGH0_END);
	ATF_CHECK_EQ(w[2].start, FIXTURE_WINDOW_HIGH1_START);
	ATF_CHECK_EQ(w[2].end, FIXTURE_WINDOW_HIGH1_END);
	/* The windows are the ones the tests of the policy use. */
	ATF_CHECK(fixture_range(PCIE_PA, 0x1000, ram, NRAM));
	ATF_CHECK(lkpi_pcie_mappings_range(PCIE_PA, 0x1000, ram, NRAM, w, n));

	/* A platform that matched no row has none: every range but RAM. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	model_acpi_tables(&m, 1);
	ATF_REQUIRE(DECIDED(&m));
	w = platform_quirks_peek_windows(&m.pq, &n);
	ATF_CHECK_EQ(w, NULL);
	ATF_CHECK_EQ(n, 0);

	/* So has one that could not be told apart (fail safe). */
	model_init(&m, 1, PQ_LOOKUP_FAILED, 0);
	model_acpi_tables(&m, 1);
	ATF_REQUIRE(DECIDED(&m));
	ATF_CHECK_EQ(platform_quirks_peek_windows(&m.pq, &n), NULL);
	ATF_CHECK_EQ(n, 0);
	model_init(&m, 1, PQ_LOOKUP_ABSENT, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(platform_quirks_peek_windows(&m.pq, &n), NULL);

	/* A boot without ACPI matches no row of ours: none. */
	model_init(&m, 0, PQ_LOOKUP_FOUND, 0);
	platform_quirks_ensure(&m.pq);
	ATF_CHECK_EQ(platform_quirks_peek_windows(&m.pq, &n), NULL);
	ATF_CHECK_EQ(n, 0);

	/* An early claim keeps the safety quirks, and the row's windows. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	ATF_CHECK_EQ(platform_quirks_take_provisional(&m.pq), 1);
	ATF_CHECK_EQ(platform_quirks_peek_windows(&m.pq, &n), NULL);
	model_acpi_tables(&m, 1);
	w = platform_quirks_peek_windows(&m.pq, &n);
	ATF_REQUIRE(w != NULL);
	ATF_CHECK_EQ(n, NFIXTURE_WINDOWS);
}

/*
 * The registry carries the windows of the row: a row with windows gives
 * them, the first row that has any wins, a row without any gives none, and
 * a row whose count is zero gives none.
 */
ATF_TC_WITHOUT_HEAD(the_lookup_carries_the_windows);
ATF_TC_BODY(the_lookup_carries_the_windows, tc)
{
	static const struct platform_window first[] = { { 0x1000, 0x2000 } };
	static const struct platform_window second[] = {
		{ 0x4000, 0x5000 }, { 0x6000, 0x7000 }
	};
	struct platform_entry platform;
	const struct platform_entry *ids[1];
	struct platform_quirk_entry table[3];
	const struct platform_quirk_entry *rows[3];
	struct platform_quirk_result r;
	struct platform_identity id;
	size_t i;

	memset(&id, 0, sizeof(id));
	id.match.kind = PMK_ACPI_OEM;
	memcpy(id.match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	memcpy(id.match.oem_id, model_oem_other, PLATFORM_OEM_ID_SIZE);
	memcpy(id.match.oem_table_id, model_table_other,
	    PLATFORM_OEM_TABLE_ID_SIZE);
	memset(&platform, 0, sizeof(platform));
	platform.match.kind = PMK_ACPI_OEM;
	memcpy(platform.match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	memcpy(platform.match.oem_id, model_oem_other, PLATFORM_OEM_ID_SIZE);
	memcpy(platform.match.oem_table_id, model_table_other,
	    PLATFORM_OEM_TABLE_ID_SIZE);
	platform.name = "first";
	ids[0] = &platform;
	memset(table, 0, sizeof(table));
	for (i = 0; i < nitems(table); i++) {
		table[i].platform = &platform;
		rows[i] = &table[i];
	}

	/* No windows in any row: none. */
	platform_quirk_lookup_in(ids, 1, rows, 3, &id, &r);
	ATF_CHECK_EQ(r.matched, 1);
	ATF_CHECK_EQ(r.windows, NULL);
	ATF_CHECK_EQ(r.nwindows, 0);

	/* A row with a count of zero has none. */
	table[0].windows = first;
	table[0].nwindows = 0;
	platform_quirk_lookup_in(ids, 1, rows, 3, &id, &r);
	ATF_CHECK_EQ(r.windows, NULL);

	/* The first row that has windows wins. */
	table[1].windows = second;
	table[1].nwindows = nitems(second);
	table[2].windows = first;
	table[2].nwindows = nitems(first);
	platform_quirk_lookup_in(ids, 1, rows, 3, &id, &r);
	ATF_CHECK_EQ(r.windows, second);
	ATF_CHECK_EQ(r.nwindows, 2);

	/* Another platform's windows, with the same fix: no change to it. */
	ATF_CHECK(lkpi_pcie_mappings_range(0x4000, 0x1000, NULL, 0, r.windows,
	    r.nwindows));
	ATF_CHECK(lkpi_pcie_mappings_range(0x6fff, 0x10, NULL, 0, r.windows,
	    r.nwindows));
	ATF_CHECK(!lkpi_pcie_mappings_range(0x5000, 0x1000, NULL, 0,
	    r.windows, r.nwindows));
	ATF_CHECK(!lkpi_pcie_mappings_range(0x7000, 0x1000, NULL, 0,
	    r.windows, r.nwindows));
	ATF_CHECK(!lkpi_pcie_mappings_range(0x3fff, 1, NULL, 0, r.windows,
	    r.nwindows));
	ATF_CHECK(lkpi_pcie_mappings_range(0x3fff, 2, NULL, 0, r.windows,
	    r.nwindows));
	/* None of the windows of the made-up platform are in it. */
	ATF_CHECK(!lkpi_pcie_mappings_range(PCIE_PA, 0x1000, NULL, 0,
	    r.windows, r.nwindows));

	/* A platform that does not match has no windows. */
	memset(id.match.oem_id, 'X', PLATFORM_OEM_ID_SIZE);
	platform_quirk_lookup_in(ids, 1, rows, 3, &id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.windows, NULL);
	ATF_CHECK_EQ(r.nwindows, 0);
}

/*
 * A platform whose windows are not known takes every range that is not
 * RAM for a window; a platform with an empty list of windows has none.
 */
ATF_TC_WITHOUT_HEAD(unknown_windows_are_every_range_but_ram);
ATF_TC_BODY(unknown_windows_are_every_range_but_ram, tc)
{
	static const struct platform_window one[] = { { 0x1000, 0x2000 } };

	ATF_CHECK(lkpi_pcie_mappings_range(OTHER_PA, 0x1000, ram, NRAM, NULL,
	    0));
	ATF_CHECK(lkpi_pcie_mappings_range(0, 0x1000, ram, NRAM, NULL, 0));
	/* RAM is never a window. */
	ATF_CHECK(!lkpi_pcie_mappings_range(0x50000000UL, 0x1000, ram, NRAM,
	    NULL, 0));
	/* The last byte before RAM and the first one after it. */
	ATF_CHECK(lkpi_pcie_mappings_range(0x3fffffffUL, 1, ram, NRAM, NULL,
	    0));
	ATF_CHECK(!lkpi_pcie_mappings_range(0x3fffffffUL, 2, ram, NRAM, NULL,
	    0));
	ATF_CHECK(lkpi_pcie_mappings_range(0x80000000UL, 1, ram, NRAM, NULL,
	    0));
	/* An empty range is in none. */
	ATF_CHECK(!lkpi_pcie_mappings_range(OTHER_PA, 0, ram, NRAM, NULL, 0));
	/* A list with no window is none, whatever the count says. */
	ATF_CHECK(!lkpi_pcie_mappings_range(OTHER_PA, 0x1000, ram, NRAM, one,
	    0));
	/* The exact edges of a window: [start, end). */
	ATF_CHECK(lkpi_pcie_mappings_range(0x1000, 1, NULL, 0, one, 1));
	ATF_CHECK(lkpi_pcie_mappings_range(0x1fff, 1, NULL, 0, one, 1));
	ATF_CHECK(!lkpi_pcie_mappings_range(0x2000, 1, NULL, 0, one, 1));
	ATF_CHECK(!lkpi_pcie_mappings_range(0xfff, 1, NULL, 0, one, 1));
	ATF_CHECK(lkpi_pcie_mappings_range(0xfff, 2, NULL, 0, one, 1));
	/* An empty window overlaps nothing. */
	{
		static const struct platform_window empty[] = {
			{ 0x1000, 0x1000 }
		};

		ATF_CHECK(!lkpi_pcie_mappings_range(0, 0x4000, NULL, 0, empty,
		    1));
	}
	/* The attribute follows the windows of the platform. */
	{
		struct lkpi_pcie_mappings_attrs other = at;

		other.windows = one;
		other.nwindows = 1;
		ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(LKMAP_MODE_KERNEL,
		    LKMAP_SCOPE_KERNEL, 0x1000, 0x1000, WC, &other, NULL, 0),
		    DEV);
		ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(LKMAP_MODE_KERNEL,
		    LKMAP_SCOPE_KERNEL, PCIE_PA, 0x1000, WC, &other, NULL, 0),
		    WC);
		/* Unknown windows: the Device attribute everywhere else. */
		other.windows = NULL;
		other.nwindows = 0;
		ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(LKMAP_MODE_KERNEL,
		    LKMAP_SCOPE_KERNEL, PCIE_PA, 0x1000, WC, &other, ram,
		    NRAM), DEV);
		ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(LKMAP_MODE_KERNEL,
		    LKMAP_SCOPE_KERNEL, 0x50000000UL, 0x1000, WC, &other, ram,
		    NRAM), WC);
	}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, the_windows_come_from_the_row);
	ATF_TP_ADD_TC(tp, the_lookup_carries_the_windows);
	ATF_TP_ADD_TC(tp, unknown_windows_are_every_range_but_ram);
	return (atf_no_error());
}
