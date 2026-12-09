/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* Tests for the identity of the Ampere Altra (altra_mcfg.h). */

#include <sys/param.h>

#include <stdint.h>
#include <string.h>
#include <strings.h>

#include <atf-c.h>

#include <arm64/ampere/altra/altra_mcfg.h>

#include "row_extract.inc"

/* An ACPI table header, as far as the identity goes: the OEM fields. */
struct oem_fields {
	char	oem_id[AMPERE_ALTRA_OEM_ID_SIZE];
	char	oem_table_id[AMPERE_ALTRA_OEM_TABLE_ID_SIZE];
	uint32_t oem_revision;
};

static void
fields(struct oem_fields *f, const char *id, const char *table_id,
    uint32_t revision)
{

	memcpy(f->oem_id, id, sizeof(f->oem_id));
	memcpy(f->oem_table_id, table_id, sizeof(f->oem_table_id));
	f->oem_revision = revision;
}

static bool
matches(const struct oem_fields *f)
{

	return (ampere_altra_match(f->oem_id, f->oem_table_id));
}

ATF_TC_WITHOUT_HEAD(altra_matches);
ATF_TC_BODY(altra_matches, tc)
{
	struct oem_fields f;

	fields(&f, "Ampere", "Altra   ", 1);
	ATF_CHECK(matches(&f));
}

ATF_TC_WITHOUT_HEAD(identity_is_spelled_at_full_width);
ATF_TC_BODY(identity_is_spelled_at_full_width, tc)
{

	ATF_CHECK_EQ(strlen(AMPERE_ALTRA_MCFG_OEM_ID),
	    (size_t)AMPERE_ALTRA_OEM_ID_SIZE);
	ATF_CHECK_EQ(strlen(AMPERE_ALTRA_MCFG_OEM_TABLE_ID),
	    (size_t)AMPERE_ALTRA_OEM_TABLE_ID_SIZE);
	ATF_CHECK_EQ(AMPERE_ALTRA_MCFG_OEM_TABLE_ID[5], ' ');
	ATF_CHECK_EQ(AMPERE_ALTRA_MCFG_OEM_TABLE_ID[6], ' ');
	ATF_CHECK_EQ(AMPERE_ALTRA_MCFG_OEM_TABLE_ID[7], ' ');
}

ATF_TC_WITHOUT_HEAD(other_machines_do_not_match);
ATF_TC_BODY(other_machines_do_not_match, tc)
{
	static const struct {
		const char *id, *table_id;
	} others[] = {
		{ "MVEBU ", "CN9130  " },
		{ "Ampere", "Altra2  " },
		{ "Ampere", "Mystique" },
		{ "AMPERE", "Altra   " },
		{ "Ampere", "altra   " },
		{ "Amper ", "Altra   " },
		{ "      ", "        " },
		{ "\0\0\0\0\0\0", "\0\0\0\0\0\0\0\0" },
	};
	struct oem_fields f;
	size_t i;

	for (i = 0; i < nitems(others); i++) {
		fields(&f, others[i].id, others[i].table_id, 1);
		ATF_CHECK_MSG(!matches(&f), "row %zu matched", i);
	}
}

/* The table ID without its padding is not the Altra: no prefix match. */
ATF_TC_WITHOUT_HEAD(another_table_id_does_not_match);
ATF_TC_BODY(another_table_id_does_not_match, tc)
{
	struct oem_fields f;
	char table_id[AMPERE_ALTRA_OEM_TABLE_ID_SIZE];
	size_t i;

	/* Every single byte of the table ID changed is a different machine. */
	for (i = 0; i < sizeof(table_id); i++) {
		memcpy(table_id, AMPERE_ALTRA_MCFG_OEM_TABLE_ID,
		    sizeof(table_id));
		table_id[i] ^= 1;
		fields(&f, AMPERE_ALTRA_MCFG_OEM_ID, table_id, 1);
		ATF_CHECK_MSG(!matches(&f), "byte %zu was not looked at", i);
	}
	fields(&f, AMPERE_ALTRA_MCFG_OEM_ID, "Altra\0\0\0", 1);
	ATF_CHECK(!matches(&f));
}

ATF_TC_WITHOUT_HEAD(any_revision_matches);
ATF_TC_BODY(any_revision_matches, tc)
{
	static const uint32_t revisions[] = { 0, 1, 2, 3, 0x7fffffff,
	    0x80000000, UINT32_MAX };
	struct oem_fields f;
	size_t i;

	for (i = 0; i < nitems(revisions); i++) {
		fields(&f, AMPERE_ALTRA_MCFG_OEM_ID,
		    AMPERE_ALTRA_MCFG_OEM_TABLE_ID, revisions[i]);
		ATF_CHECK_MSG(matches(&f), "revision %u", revisions[i]);
	}
}

/* No table: not an Altra, and nothing to say about it. */
ATF_TC_WITHOUT_HEAD(no_table_is_not_an_altra);
ATF_TC_BODY(no_table_is_not_an_altra, tc)
{
	struct arm64_pcie_detection d;

	d = ampere_altra_detect_table(false, false, NULL, NULL);
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_NO);
	ATF_CHECK(d.reason == NULL);
}

/*
 * A table that cannot be read leaves the machine unknown, with a reason that
 * names no vendor: it is said of a machine that may be any.
 */
ATF_TC_WITHOUT_HEAD(unreadable_table_leaves_the_machine_unknown);
ATF_TC_BODY(unreadable_table_leaves_the_machine_unknown, tc)
{
	struct arm64_pcie_detection d;

	d = ampere_altra_detect_table(true, false, NULL, NULL);
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_UNKNOWN);
	ATF_REQUIRE(d.reason != NULL);
	ATF_CHECK_STREQ(d.reason, AMPERE_ALTRA_MCFG_UNREADABLE);
	ATF_CHECK(strstr(d.reason, "MCFG") != NULL);
	ATF_CHECK(strcasestr(d.reason, "ampere") == NULL);
	ATF_CHECK(strcasestr(d.reason, "altra") == NULL);
}

/* A table that was read says yes for an Altra and no for anything else. */
ATF_TC_WITHOUT_HEAD(readable_table_decides);
ATF_TC_BODY(readable_table_decides, tc)
{
	struct arm64_pcie_detection d;
	struct oem_fields f;

	fields(&f, AMPERE_ALTRA_MCFG_OEM_ID, AMPERE_ALTRA_MCFG_OEM_TABLE_ID, 1);
	d = ampere_altra_detect_table(true, true, f.oem_id, f.oem_table_id);
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_YES);
	ATF_CHECK(d.reason == NULL);
	fields(&f, "MVEBU ", "CN9130  ", 1);
	d = ampere_altra_detect_table(true, true, f.oem_id, f.oem_table_id);
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_NO);
	ATF_CHECK(d.reason == NULL);
}

/* The row of the host bridge table spells what this header spells. */
ATF_TC_WITHOUT_HEAD(ids_agree_with_the_ecam_row);
ATF_TC_BODY(ids_agree_with_the_ecam_row, tc)
{

	ATF_CHECK_STREQ(ECAM_ROW_OEM_ID, AMPERE_ALTRA_MCFG_OEM_ID);
	ATF_CHECK_STREQ(ECAM_ROW_OEM_TABLE_ID,
	    AMPERE_ALTRA_MCFG_OEM_TABLE_ID);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, altra_matches);
	ATF_TP_ADD_TC(tp, identity_is_spelled_at_full_width);
	ATF_TP_ADD_TC(tp, other_machines_do_not_match);
	ATF_TP_ADD_TC(tp, another_table_id_does_not_match);
	ATF_TP_ADD_TC(tp, any_revision_matches);
	ATF_TP_ADD_TC(tp, no_table_is_not_an_altra);
	ATF_TP_ADD_TC(tp, unreadable_table_leaves_the_machine_unknown);
	ATF_TP_ADD_TC(tp, readable_table_decides);
	ATF_TP_ADD_TC(tp, ids_agree_with_the_ecam_row);
	return (atf_no_error());
}
