/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the registration of platforms: the identities and the rows of
 * quirks are collected by the linker from the files of the platforms, and
 * the lookup gives what they say, whatever the order of the files.  The
 * platform that these tests link is the made-up one of fixtures/.
 */

#include <sys/param.h>

#include <string.h>

#include <sys/platform_quirks.h>

#include <atf-c.h>

#include "fixtures.h"

/* The platform of the fixture is registered: two identities and one row. */
ATF_TC_WITHOUT_HEAD(identities_and_rows_are_collected);
ATF_TC_BODY(identities_and_rows_are_collected, tc)
{

	ATF_CHECK_EQ(SET_COUNT(platform_entry_set), 2);
	ATF_CHECK_EQ(SET_COUNT(platform_quirk_entry_set), 1);
}

/* A row is for a platform that is registered, never for a stranger. */
ATF_TC_WITHOUT_HEAD(every_row_has_a_registered_platform);
ATF_TC_BODY(every_row_has_a_registered_platform, tc)
{
	const struct platform_quirk_entry *const *row;
	const struct platform_entry *const *id;
	int found;

	SET_FOREACH(row, platform_quirk_entry_set) {
		ATF_REQUIRE((*row)->platform != NULL);
		found = 0;
		SET_FOREACH(id, platform_entry_set)
			if (*id == (*row)->platform)
				found = 1;
		ATF_CHECK_EQ(found, 1);
	}
}

/*
 * Each identity matches by itself: the one that has a row gets its quirks,
 * and the one that has none is a platform that is known and needs nothing.
 */
ATF_TC_WITHOUT_HEAD(each_identity_matches_independently);
ATF_TC_BODY(each_identity_matches_independently, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	fixture_identity(&id);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 1);
	ATF_CHECK_STREQ(r.name, FIXTURE_NAME);
	ATF_CHECK_STREQ(r.reference, FIXTURE_REFERENCE);
	ATF_CHECK_EQ(r.flags, FIXTURE_FLAGS);

	fixture_fdt_identity(&id);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 1);
	ATF_CHECK_STREQ(r.name, FIXTURE_FDT_NAME);
	ATF_CHECK_EQ(r.reference, NULL);
	ATF_CHECK_EQ(r.flags, PQ_QUIRK_NONE);
}

/* A platform that is registered and has no row has no quirk. */
ATF_TC_WITHOUT_HEAD(an_identity_without_a_row_has_no_quirk);
ATF_TC_BODY(an_identity_without_a_row_has_no_quirk, tc)
{
	static const struct platform_entry platform = {
		.match = {
			.kind = PMK_FDT_COMPAT,
			.compatible = "other,board",
		},
		.name = "Other Board",
		.reference = "Other erratum 2",
	};
	const struct platform_entry *const ids[] = { &platform };
	struct platform_quirk_result r;
	struct platform_identity id;

	memset(&id, 0, sizeof(id));
	id.match.kind = PMK_FDT_COMPAT;
	strlcpy(id.match.compatible, "other,board", sizeof(id.match.compatible));
	id.compatible_len = strlen(id.match.compatible) + 1;
	platform_quirk_lookup_in(ids, nitems(ids), NULL, 0, &id, &r);
	ATF_CHECK_EQ(r.matched, 1);
	ATF_CHECK_EQ(r.flags, PQ_QUIRK_NONE);
	ATF_CHECK_STREQ(r.name, "Other Board");
	/* The identity says why, even when no fix is there. */
	ATF_CHECK_STREQ(r.reference, "Other erratum 2");
}

/*
 * The references of the identity and of the rows are each given once, and
 * in the same order whatever the order of the rows: the link order of the
 * files of a platform is not something the boot line may depend on.
 */
ATF_TC_WITHOUT_HEAD(references_are_joined_once_in_order);
ATF_TC_BODY(references_are_joined_once_in_order, tc)
{
	static const struct platform_entry platform = {
		.match = {
			.kind = PMK_FDT_COMPAT,
			.compatible = "other,board",
		},
		.name = "Other Board",
		.reference = "Zeta erratum",
	};
	static const struct platform_quirk_entry a = {
		.platform = &platform, .flags = PQ_PCIE_ECAM_32BIT_READS,
		.reference = "Beta erratum",
	};
	static const struct platform_quirk_entry b = {
		.platform = &platform, .flags = PQ_ALIGN_FIXUP,
		.reference = "Alpha erratum",
	};
	static const struct platform_quirk_entry c = {
		.platform = &platform, .flags = PQ_PCIE_DEVICE_MAPPINGS,
		.reference = "Beta erratum",
	};
	const struct platform_entry *const ids[] = { &platform };
	const struct platform_quirk_entry *const forward[] = { &a, &b, &c };
	const struct platform_quirk_entry *const reverse[] = { &c, &b, &a };
	struct platform_quirk_result r;
	struct platform_identity id;

	memset(&id, 0, sizeof(id));
	id.match.kind = PMK_FDT_COMPAT;
	strlcpy(id.match.compatible, "other,board", sizeof(id.match.compatible));
	id.compatible_len = strlen(id.match.compatible) + 1;
	platform_quirk_lookup_in(ids, nitems(ids), forward, nitems(forward), &id,
	    &r);
	ATF_CHECK_STREQ(r.reference,
	    "Alpha erratum; Beta erratum; Zeta erratum");
	ATF_CHECK_EQ(r.flags, PQ_PCIE_ECAM_32BIT_READS | PQ_ALIGN_FIXUP |
	    PQ_PCIE_DEVICE_MAPPINGS);
	platform_quirk_lookup_in(ids, nitems(ids), reverse, nitems(reverse), &id,
	    &r);
	ATF_CHECK_STREQ(r.reference,
	    "Alpha erratum; Beta erratum; Zeta erratum");
}

/* A row of a platform that did not match adds nothing. */
ATF_TC_WITHOUT_HEAD(a_row_of_another_platform_adds_nothing);
ATF_TC_BODY(a_row_of_another_platform_adds_nothing, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	fixture_identity(&id);
	id.match.oem_revision += 1;
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.flags, PQ_QUIRK_NONE);
	ATF_CHECK_EQ(r.reference, NULL);
	ATF_CHECK_STREQ(r.near_name, FIXTURE_NAME);
}

/*
 * There is no limit to the references that a platform gives: with many
 * rows, each one is given, once, in the order of the text and whatever the
 * order of the rows was.
 */
#define	MANY_ROWS	12

ATF_TC_WITHOUT_HEAD(many_references_are_all_given);
ATF_TC_BODY(many_references_are_all_given, tc)
{
	static const struct platform_entry platform = {
		.match = {
			.kind = PMK_FDT_COMPAT,
			.compatible = "other,board",
		},
		.name = "Other Board",
	};
	static const char *const text[MANY_ROWS] = { "erratum 01", "erratum 02",
	    "erratum 03", "erratum 04", "erratum 05", "erratum 06",
	    "erratum 07", "erratum 08", "erratum 09", "erratum 10",
	    "erratum 11", "erratum 12" };
	struct platform_quirk_entry rows[MANY_ROWS];
	const struct platform_quirk_entry *forward[MANY_ROWS];
	const struct platform_quirk_entry *reverse[MANY_ROWS];
	const struct platform_entry *const ids[] = { &platform };
	struct platform_quirk_result r;
	struct platform_identity id;
	char expected[PLATFORM_REFERENCE_SIZE];
	size_t i;

	expected[0] = '\0';
	for (i = 0; i < MANY_ROWS; i++) {
		rows[i].platform = &platform;
		rows[i].flags = PQ_ALIGN_FIXUP;
		rows[i].reference = text[i];
		forward[i] = &rows[i];
		reverse[MANY_ROWS - 1 - i] = &rows[i];
		if (i > 0)
			strlcat(expected, "; ", sizeof(expected));
		strlcat(expected, text[i], sizeof(expected));
	}
	memset(&id, 0, sizeof(id));
	id.match.kind = PMK_FDT_COMPAT;
	strlcpy(id.match.compatible, "other,board", sizeof(id.match.compatible));
	id.compatible_len = strlen(id.match.compatible) + 1;
	platform_quirk_lookup_in(ids, nitems(ids), forward, MANY_ROWS, &id, &r);
	ATF_CHECK_STREQ(r.reference, expected);
	platform_quirk_lookup_in(ids, nitems(ids), reverse, MANY_ROWS, &id, &r);
	ATF_CHECK_STREQ(r.reference, expected);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, identities_and_rows_are_collected);
	ATF_TP_ADD_TC(tp, every_row_has_a_registered_platform);
	ATF_TP_ADD_TC(tp, each_identity_matches_independently);
	ATF_TP_ADD_TC(tp, an_identity_without_a_row_has_no_quirk);
	ATF_TP_ADD_TC(tp, references_are_joined_once_in_order);
	ATF_TP_ADD_TC(tp, a_row_of_another_platform_adds_nothing);
	ATF_TP_ADD_TC(tp, many_references_are_all_given);
	return (atf_no_error());
}
