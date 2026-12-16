/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the table of machines that are told from the identity of their
 * MCFG table (pcie_mcfg_quirks.h), and for how a machine is recognised with
 * such an identity: the whole path from the lookup of the table to the
 * verdict runs, against a fake firmware, through the framework's recognition
 * (pcie_mcfg_detect.h), which has tests of its own.  The tests use a row of
 * their own for the machine, so that they hold for any row of the table, and
 * one test goes through every row that the table has.
 */

#include <sys/param.h>

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <atf-c.h>

#include "mcfg_fake_firmware.h"

#include <dev/pci/pcie_mcfg_quirks_table.h>

/* The segments that the test asks about: a machine of several sockets. */
#define	SEGMENTS	4

/* The row of the made-up machine, and the table that has just that row. */
static const struct pcie_mcfg_identity fixture_ids[] = {
	{ "FIXTUR", "ROW ONE " },
};

static const struct fake_table fixture_table = { "FIXTUR", "ROW ONE " };
static const struct fake_table other_table = { "OTHERS", "OTHER   " };

/* Is this the made-up machine's? */
static bool
fixture_match(const char *oem_id, const char *oem_table_id)
{

	return (pcie_mcfg_identity_listed(fixture_ids, nitems(fixture_ids),
	    oem_id, oem_table_id));
}

/* Is this bridge the made-up machine's? */
static bool
fixture_claims_bridge(const struct pcie_bridge_id *id)
{

	return (fixture_match(id->oem_id, id->oem_table_id));
}

/* The verdict of the detection of the made-up machine over the firmware. */
static struct pcie_detection
detect(enum acpi_table_lookup answer, const struct fake_table *t,
    bool map_fails)
{

	fake_firmware(answer, t, map_fails);
	return (pcie_mcfg_detect_from(&fake_source, fixture_match));
}

/* The identity is the two fields, at full width, and nothing shorter. */
ATF_TC_WITHOUT_HEAD(identity_matches_at_full_width);
ATF_TC_BODY(identity_matches_at_full_width, tc)
{

	ATF_CHECK(fixture_match(fixture_table.oem_id,
	    fixture_table.oem_table_id));
	ATF_CHECK(!fixture_match(other_table.oem_id,
	    other_table.oem_table_id));
	/* Either field alone is not enough. */
	ATF_CHECK(!fixture_match(fixture_table.oem_id,
	    other_table.oem_table_id));
	ATF_CHECK(!fixture_match(other_table.oem_id,
	    fixture_table.oem_table_id));
}

/* Every byte of the identity matters: one byte changed is another machine. */
ATF_TC_WITHOUT_HEAD(identity_every_byte_matters);
ATF_TC_BODY(identity_every_byte_matters, tc)
{
	struct fake_table t;
	size_t i;

	for (i = 0; i < PCIE_OEM_ID_SIZE; i++) {
		t = fixture_table;
		t.oem_id[i] ^= 1;
		ATF_CHECK_MSG(!fixture_match(t.oem_id, t.oem_table_id),
		    "oem id byte %zu", i);
	}
	for (i = 0; i < PCIE_OEM_TABLE_ID_SIZE; i++) {
		t = fixture_table;
		t.oem_table_id[i] ^= 1;
		ATF_CHECK_MSG(!fixture_match(t.oem_id, t.oem_table_id),
		    "table id byte %zu", i);
	}
}

/*
 * Every bridge that the table describes is the machine's, whatever its
 * segment and bus range, and no bridge of another table is.
 */
ATF_TC_WITHOUT_HEAD(every_bridge_of_a_listed_table_is_claimed);
ATF_TC_BODY(every_bridge_of_a_listed_table_is_claimed, tc)
{
	static const struct {
		u_int segment, first, last;
	} spans[] = {
		{ .segment = 0, .first = 0, .last = 0x1f },
		{ .segment = 1, .first = 0x20, .last = 0x3f },
		{ .segment = 2, .first = 0x40, .last = 0x5f },
		{ .segment = 3, .first = 0, .last = 0xff },
		{ .segment = 0x8001, .first = 0, .last = 0x7f },
	};
	struct pcie_bridge_id id;
	size_t i;

	for (i = 0; i < nitems(spans); i++) {
		id.oem_id = fixture_table.oem_id;
		id.oem_table_id = fixture_table.oem_table_id;
		id.segment = spans[i].segment;
		id.bus_start = spans[i].first;
		id.bus_end = spans[i].last;
		ATF_CHECK_MSG(fixture_claims_bridge(&id), "segment %u",
		    spans[i].segment);
		id.oem_id = other_table.oem_id;
		id.oem_table_id = other_table.oem_table_id;
		ATF_CHECK_MSG(!fixture_claims_bridge(&id), "segment %u",
		    spans[i].segment);
	}
}

/*
 * What the table declares for each bridge it claims is read through the
 * registration, not spelled here: a platform made of the fields that the
 * table registers with (all but its detection, which only the kernel has)
 * registers, and every bridge of a listed table, of any number of segments,
 * comes out reading aligned dwords with Device windows, while another table's
 * bridge keeps the stock read.  Removing a field or a property from the
 * header fails it.  The platform of the table's own fields is registered
 * beside one of the made-up machine, so that the same registry holds both:
 * a bridge of the made-up machine is claimed by its platform, and a bridge
 * of every row of the table that ships by the table's own.
 */
static const struct pcie_platform shipped_platform = {
	PCIE_MCFG_QUIRK_PLATFORM_FIELDS,
};
PCIE_PLATFORM(shipped_platform);

static const struct pcie_platform fixture_platform = {
	.name = PCIE_MCFG_QUIRK_NAME,
	.claims_bridge = fixture_claims_bridge,
	.props = PCIE_MCFG_QUIRK_BRIDGE_PROPS,
};
PCIE_PLATFORM(fixture_platform);

ATF_TC_WITHOUT_HEAD(bridges_get_the_listed_properties);
ATF_TC_BODY(bridges_get_the_listed_properties, tc)
{
	struct pcie_bridge_resolved r;
	struct pcie_bridge_id id;
	u_int segment;

	for (segment = 0; segment < SEGMENTS; segment++) {
		id.oem_id = fixture_table.oem_id;
		id.oem_table_id = fixture_table.oem_table_id;
		id.segment = segment;
		id.bus_start = segment * 0x40;
		id.bus_end = segment * 0x40 + 0x3f;
		r = pcie_bridge_resolve(&id);
		ATF_CHECK_EQ_MSG(r.props.ecam_read,
		    PCIE_ECAM_MODE_ALIGNED_DWORD, "segment %u", segment);
		ATF_CHECK_EQ_MSG(r.props.windows, PCIE_WINDOWS_DEVICE,
		    "segment %u", segment);
		ATF_CHECK_EQ(r.nclaims, 1U);
		ATF_CHECK_STREQ(r.first_claim, PCIE_MCFG_QUIRK_NAME);
	}
	id.oem_id = other_table.oem_id;
	id.oem_table_id = other_table.oem_table_id;
	id.segment = 0;
	id.bus_start = 0;
	id.bus_end = 0xff;
	r = pcie_bridge_resolve(&id);
	ATF_CHECK_EQ(r.props.ecam_read, PCIE_ECAM_MODE_AS_ASKED);
	ATF_CHECK_EQ(r.props.windows, PCIE_WINDOWS_AS_ASKED);
	ATF_CHECK_EQ(r.nclaims, 0U);
}

/*
 * Every row of the table that ships is a whole identity, is claimed through
 * the table's own registration with the properties, and is recognised from a
 * table with that identity, which is unmapped once.
 */
ATF_TC_WITHOUT_HEAD(every_row_of_the_table_is_claimed_and_recognised);
ATF_TC_BODY(every_row_of_the_table_is_claimed_and_recognised, tc)
{
	struct pcie_bridge_resolved r;
	struct pcie_bridge_id id;
	struct fake_table t;
	struct pcie_detection d;
	size_t i;

	ATF_REQUIRE(nitems(pcie_mcfg_quirk_ids) > 0);
	for (i = 0; i < nitems(pcie_mcfg_quirk_ids); i++) {
		/* The row is whole: each string fills the width of its field. */
		ATF_CHECK_EQ_MSG(strlen(pcie_mcfg_quirk_ids[i].oem_id),
		    (size_t)PCIE_OEM_ID_SIZE, "row %zu oem id", i);
		ATF_CHECK_EQ_MSG(strlen(pcie_mcfg_quirk_ids[i].oem_table_id),
		    (size_t)PCIE_OEM_TABLE_ID_SIZE, "row %zu table id", i);
		memset(&t, 0, sizeof(t));
		memcpy(t.oem_id, pcie_mcfg_quirk_ids[i].oem_id,
		    PCIE_OEM_ID_SIZE);
		memcpy(t.oem_table_id, pcie_mcfg_quirk_ids[i].oem_table_id,
		    PCIE_OEM_TABLE_ID_SIZE);
		ATF_CHECK_MSG(pcie_mcfg_quirk_match(t.oem_id, t.oem_table_id),
		    "row %zu", i);
		id.oem_id = t.oem_id;
		id.oem_table_id = t.oem_table_id;
		id.segment = 1;
		id.bus_start = 0;
		id.bus_end = 0xff;
		r = pcie_bridge_resolve(&id);
		ATF_CHECK_EQ_MSG(r.props.ecam_read,
		    PCIE_ECAM_MODE_ALIGNED_DWORD, "row %zu", i);
		ATF_CHECK_EQ_MSG(r.props.windows, PCIE_WINDOWS_DEVICE,
		    "row %zu", i);
		ATF_CHECK_EQ_MSG(r.nclaims, 1U, "row %zu", i);
		fake_firmware(ACPI_TABLE_LOOKUP_FOUND, &t, false);
		d = pcie_mcfg_detect_from(&fake_source, pcie_mcfg_quirk_match);
		ATF_CHECK_EQ_MSG(d.verdict, PCIE_DETECT_YES, "row %zu", i);
		ATF_CHECK_EQ_MSG(unmaps, 1U, "row %zu", i);
	}
	ATF_CHECK(!pcie_mcfg_quirk_match(other_table.oem_id,
	    other_table.oem_table_id));
}

/* A machine with no MCFG table matches no row, and nothing is mapped. */
ATF_TC_WITHOUT_HEAD(no_table_is_no_match);
ATF_TC_BODY(no_table_is_no_match, tc)
{
	struct pcie_detection d;

	d = detect(ACPI_TABLE_LOOKUP_ABSENT, &fixture_table, false);
	ATF_CHECK_EQ(d.verdict, PCIE_DETECT_NO);
	ATF_CHECK_STREQ(asked_signature, MCFG_SIGNATURE);
	ATF_CHECK_EQ(maps, 0U);
	ATF_CHECK_EQ(id_reads, 0U);
	ATF_CHECK_EQ(unmaps, 0U);
}

/* A table that the firmware lists and that cannot be looked up: cannot tell. */
ATF_TC_WITHOUT_HEAD(unreadable_lookup_cannot_tell);
ATF_TC_BODY(unreadable_lookup_cannot_tell, tc)
{
	struct pcie_detection d;

	d = detect(ACPI_TABLE_LOOKUP_UNREADABLE, &fixture_table, false);
	ATF_CHECK_EQ(d.verdict, PCIE_DETECT_UNKNOWN);
	ATF_REQUIRE(d.reason != NULL);
	ATF_CHECK_STREQ(d.reason, PCIE_MCFG_UNREADABLE);
	/* The reason names no platform, and nothing was mapped. */
	ATF_CHECK(strstr(d.reason, "MCFG") != NULL);
	ATF_CHECK(strstr(d.reason, PCIE_MCFG_QUIRK_NAME) == NULL);
	ATF_CHECK(strstr(d.reason, fixture_table.oem_id) == NULL);
	ATF_CHECK_EQ(maps, 0U);
	ATF_CHECK_EQ(id_reads, 0U);
}

/* A table that is found and cannot be mapped: cannot tell, nothing unmapped. */
ATF_TC_WITHOUT_HEAD(found_but_unmappable_cannot_tell);
ATF_TC_BODY(found_but_unmappable_cannot_tell, tc)
{
	struct pcie_detection d;

	d = detect(ACPI_TABLE_LOOKUP_FOUND, &fixture_table, true);
	ATF_CHECK_EQ(d.verdict, PCIE_DETECT_UNKNOWN);
	ATF_CHECK_STREQ(d.reason, PCIE_MCFG_UNREADABLE);
	ATF_CHECK_EQ(maps, 1U);
	/* It was the table that the lookup found that was mapped. */
	ATF_CHECK_EQ(mapped_pa, (uint64_t)FAKE_TABLE_PA);
	ATF_CHECK_STREQ(mapped_signature, MCFG_SIGNATURE);
	ATF_CHECK_EQ(id_reads, 0U);
	ATF_CHECK_EQ(unmaps, 0U);
}

/* A table that was read: its header says, and it is unmapped once. */
ATF_TC_WITHOUT_HEAD(table_that_was_read_is_judged_and_unmapped);
ATF_TC_BODY(table_that_was_read_is_judged_and_unmapped, tc)
{
	struct pcie_detection d;

	d = detect(ACPI_TABLE_LOOKUP_FOUND, &fixture_table, false);
	ATF_CHECK_EQ(d.verdict, PCIE_DETECT_YES);
	ATF_CHECK_EQ(maps, 1U);
	ATF_CHECK_EQ(mapped_pa, (uint64_t)FAKE_TABLE_PA);
	ATF_CHECK_STREQ(mapped_signature, MCFG_SIGNATURE);
	ATF_CHECK_EQ(id_reads, 1U);
	ATF_CHECK_EQ(unmaps, 1U);
	d = detect(ACPI_TABLE_LOOKUP_FOUND, &other_table, false);
	ATF_CHECK_EQ(d.verdict, PCIE_DETECT_NO);
	ATF_CHECK(d.reason == NULL);
	ATF_CHECK_EQ(unmaps, 1U);
}

/* An answer of the lookup that is none of the three: a table not read. */
ATF_TC_WITHOUT_HEAD(unknown_lookup_answer_cannot_tell);
ATF_TC_BODY(unknown_lookup_answer_cannot_tell, tc)
{
	struct pcie_detection d;

	d = detect((enum acpi_table_lookup)LOOKUP_NOT_AN_ANSWER,
	    &fixture_table, false);
	ATF_CHECK_EQ(d.verdict, PCIE_DETECT_UNKNOWN);
	ATF_CHECK_STREQ(d.reason, PCIE_MCFG_UNREADABLE);
	ATF_CHECK_EQ(maps, 0U);
	ATF_CHECK_EQ(id_reads, 0U);
	ATF_CHECK_EQ(unmaps, 0U);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, identity_matches_at_full_width);
	ATF_TP_ADD_TC(tp, identity_every_byte_matters);
	ATF_TP_ADD_TC(tp, every_bridge_of_a_listed_table_is_claimed);
	ATF_TP_ADD_TC(tp, bridges_get_the_listed_properties);
	ATF_TP_ADD_TC(tp, every_row_of_the_table_is_claimed_and_recognised);
	ATF_TP_ADD_TC(tp, no_table_is_no_match);
	ATF_TP_ADD_TC(tp, unreadable_lookup_cannot_tell);
	ATF_TP_ADD_TC(tp, found_but_unmappable_cannot_tell);
	ATF_TP_ADD_TC(tp, table_that_was_read_is_judged_and_unmapped);
	ATF_TP_ADD_TC(tp, unknown_lookup_answer_cannot_tell);
	return (atf_no_error());
}
