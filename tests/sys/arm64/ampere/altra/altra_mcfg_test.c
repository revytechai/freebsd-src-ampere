/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the identity and the properties of the Ampere Altra, and for how
 * the machine is recognised from its MCFG table (altra_mcfg.h): the whole
 * path from the lookup of the table to the verdict runs, against a fake
 * firmware.
 */

#include <sys/param.h>

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <atf-c.h>

#include "altra_mcfg.h"

/* The physical address that the made-up firmware gives for the table. */
#define	FAKE_TABLE_PA		0x1000

/* The signature of the table that the machine is recognised from. */
#define	MCFG_SIGNATURE		"MCFG"

/* A value that the lookup never answers. */
#define	LOOKUP_NOT_AN_ANSWER	99

/* The segments that the test asks about: a machine of several sockets. */
#define	SEGMENTS	4

/* The identity of a table: the two fields of its header, at full width. */
struct fake_table {
	char	oem_id[ARM64_PCIE_OEM_ID_SIZE + 1];
	char	oem_table_id[ARM64_PCIE_OEM_TABLE_ID_SIZE + 1];
};

static const struct fake_table altra_table = { "Ampere", "Altra   " };
static const struct fake_table other_table = { "OTHERS", "OTHER   " };

/* What the made-up firmware answers, and what the detection did with it. */
static enum acpi_table_lookup fake_answer;
static const struct fake_table *fake_table_mapped;
static bool fake_map_fails;
static u_int lookups, maps, unmaps, id_reads;
static char asked_signature[8];
static char mapped_signature[8];
static uint64_t mapped_pa;

static enum acpi_table_lookup
fake_lookup(const char *sig, uint64_t *pa)
{

	lookups++;
	strlcpy(asked_signature, sig, sizeof(asked_signature));
	*pa = FAKE_TABLE_PA;
	return (fake_answer);
}

static void *
fake_map(uint64_t pa, const char *sig)
{

	maps++;
	mapped_pa = pa;
	strlcpy(mapped_signature, sig, sizeof(mapped_signature));
	return (fake_map_fails ? NULL : (void *)(uintptr_t)fake_table_mapped);
}

static void
fake_unmap(void *table)
{

	ATF_CHECK(table == fake_table_mapped);
	unmaps++;
}

static void
fake_ids(const void *table, const char **oem_id, const char **oem_table_id)
{
	const struct fake_table *t = table;

	id_reads++;
	*oem_id = t->oem_id;
	*oem_table_id = t->oem_table_id;
}

static const struct altra_mcfg_source fake_source = {
	.signature = "MCFG",
	.lookup = fake_lookup,
	.map = fake_map,
	.unmap = fake_unmap,
	.ids = fake_ids,
};

static struct arm64_pcie_detection
detect(enum acpi_table_lookup answer, const struct fake_table *t,
    bool map_fails)
{

	fake_answer = answer;
	fake_table_mapped = t;
	fake_map_fails = map_fails;
	lookups = maps = unmaps = id_reads = 0;
	asked_signature[0] = mapped_signature[0] = '\0';
	mapped_pa = 0;
	return (altra_mcfg_detect_from(&fake_source));
}

/* The identity is the two fields, at full width, and nothing shorter. */
ATF_TC_WITHOUT_HEAD(identity_matches_at_full_width);
ATF_TC_BODY(identity_matches_at_full_width, tc)
{

	ATF_CHECK(ampere_altra_match(altra_table.oem_id,
	    altra_table.oem_table_id));
	ATF_CHECK(!ampere_altra_match(other_table.oem_id,
	    other_table.oem_table_id));
	/* Either field alone is not enough. */
	ATF_CHECK(!ampere_altra_match(altra_table.oem_id,
	    other_table.oem_table_id));
	ATF_CHECK(!ampere_altra_match(other_table.oem_id,
	    altra_table.oem_table_id));
}

/* Every byte of the identity matters: one byte changed is another machine. */
ATF_TC_WITHOUT_HEAD(identity_every_byte_matters);
ATF_TC_BODY(identity_every_byte_matters, tc)
{
	struct fake_table t;
	size_t i;

	for (i = 0; i < ARM64_PCIE_OEM_ID_SIZE; i++) {
		t = altra_table;
		t.oem_id[i] ^= 1;
		ATF_CHECK_MSG(!ampere_altra_match(t.oem_id, t.oem_table_id),
		    "oem id byte %zu", i);
	}
	for (i = 0; i < ARM64_PCIE_OEM_TABLE_ID_SIZE; i++) {
		t = altra_table;
		t.oem_table_id[i] ^= 1;
		ATF_CHECK_MSG(!ampere_altra_match(t.oem_id, t.oem_table_id),
		    "table id byte %zu", i);
	}
}

/*
 * Every bridge that the table describes is the Altra's, whatever its segment
 * and bus range, and no bridge of another table is.
 */
ATF_TC_WITHOUT_HEAD(every_bridge_of_the_table_is_claimed);
ATF_TC_BODY(every_bridge_of_the_table_is_claimed, tc)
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
	struct arm64_pcie_bridge_id id;
	size_t i;

	for (i = 0; i < nitems(spans); i++) {
		id.oem_id = altra_table.oem_id;
		id.oem_table_id = altra_table.oem_table_id;
		id.segment = spans[i].segment;
		id.bus_start = spans[i].first;
		id.bus_end = spans[i].last;
		ATF_CHECK_MSG(ampere_altra_claims_bridge(&id), "segment %u",
		    spans[i].segment);
		id.oem_id = other_table.oem_id;
		id.oem_table_id = other_table.oem_table_id;
		ATF_CHECK_MSG(!ampere_altra_claims_bridge(&id), "segment %u",
		    spans[i].segment);
	}
}

/*
 * What the Altra declares for each bridge it claims is read through the
 * registration, not spelled here: a platform made of the fields that the
 * Altra registers with (all but its detection, which only the kernel has)
 * registers, and every bridge of the table, of any number of segments, comes
 * out reading aligned dwords with Device windows, while another table's
 * bridge keeps the stock read.  Removing a field or a property from the
 * header fails it.
 */
static const struct arm64_pcie_platform altra_platform = {
	AMPERE_ALTRA_PLATFORM_FIELDS,
};
ARM64_PCIE_PLATFORM(altra_platform);

ATF_TC_WITHOUT_HEAD(bridges_get_the_altra_properties);
ATF_TC_BODY(bridges_get_the_altra_properties, tc)
{
	struct arm64_pcie_bridge_resolved r;
	struct arm64_pcie_bridge_id id;
	u_int segment;

	for (segment = 0; segment < SEGMENTS; segment++) {
		id.oem_id = altra_table.oem_id;
		id.oem_table_id = altra_table.oem_table_id;
		id.segment = segment;
		id.bus_start = segment * 0x40;
		id.bus_end = segment * 0x40 + 0x3f;
		r = arm64_pcie_bridge_resolve(&id);
		ATF_CHECK_EQ_MSG(r.props.ecam_read,
		    PCIE_ECAM_MODE_ALIGNED_DWORD, "segment %u", segment);
		ATF_CHECK_EQ_MSG(r.props.windows, ARM64_PCIE_WINDOWS_DEVICE,
		    "segment %u", segment);
		ATF_CHECK_EQ(r.nclaims, 1U);
		ATF_CHECK_STREQ(r.first_claim, AMPERE_ALTRA_NAME);
	}
	id.oem_id = other_table.oem_id;
	id.oem_table_id = other_table.oem_table_id;
	id.segment = 0;
	id.bus_start = 0;
	id.bus_end = 0xff;
	r = arm64_pcie_bridge_resolve(&id);
	ATF_CHECK_EQ(r.props.ecam_read, PCIE_ECAM_MODE_AS_ASKED);
	ATF_CHECK_EQ(r.props.windows, ARM64_PCIE_WINDOWS_AS_ASKED);
	ATF_CHECK_EQ(r.nclaims, 0U);
}

/* A machine with no MCFG table is no Altra, and nothing is mapped. */
ATF_TC_WITHOUT_HEAD(no_table_is_no_altra);
ATF_TC_BODY(no_table_is_no_altra, tc)
{
	struct arm64_pcie_detection d;

	d = detect(ACPI_TABLE_LOOKUP_ABSENT, &altra_table, false);
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_NO);
	ATF_CHECK_STREQ(asked_signature, MCFG_SIGNATURE);
	ATF_CHECK_EQ(maps, 0U);
	ATF_CHECK_EQ(id_reads, 0U);
	ATF_CHECK_EQ(unmaps, 0U);
}

/* A table that the firmware lists and that cannot be looked up: cannot tell. */
ATF_TC_WITHOUT_HEAD(unreadable_lookup_cannot_tell);
ATF_TC_BODY(unreadable_lookup_cannot_tell, tc)
{
	struct arm64_pcie_detection d;

	d = detect(ACPI_TABLE_LOOKUP_UNREADABLE, &altra_table, false);
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_UNKNOWN);
	ATF_REQUIRE(d.reason != NULL);
	ATF_CHECK_STREQ(d.reason, AMPERE_ALTRA_MCFG_UNREADABLE);
	/* The reason names no platform, and nothing was mapped. */
	ATF_CHECK(strstr(d.reason, "MCFG") != NULL);
	ATF_CHECK(strstr(d.reason, "Ampere") == NULL);
	ATF_CHECK(strstr(d.reason, "Altra") == NULL);
	ATF_CHECK_EQ(maps, 0U);
	ATF_CHECK_EQ(id_reads, 0U);
}

/* A table that is found and cannot be mapped: cannot tell, nothing unmapped. */
ATF_TC_WITHOUT_HEAD(found_but_unmappable_cannot_tell);
ATF_TC_BODY(found_but_unmappable_cannot_tell, tc)
{
	struct arm64_pcie_detection d;

	d = detect(ACPI_TABLE_LOOKUP_FOUND, &altra_table, true);
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_UNKNOWN);
	ATF_CHECK_STREQ(d.reason, AMPERE_ALTRA_MCFG_UNREADABLE);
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
	struct arm64_pcie_detection d;

	d = detect(ACPI_TABLE_LOOKUP_FOUND, &altra_table, false);
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_YES);
	ATF_CHECK_EQ(maps, 1U);
	ATF_CHECK_EQ(mapped_pa, (uint64_t)FAKE_TABLE_PA);
	ATF_CHECK_STREQ(mapped_signature, MCFG_SIGNATURE);
	ATF_CHECK_EQ(id_reads, 1U);
	ATF_CHECK_EQ(unmaps, 1U);
	d = detect(ACPI_TABLE_LOOKUP_FOUND, &other_table, false);
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_NO);
	ATF_CHECK(d.reason == NULL);
	ATF_CHECK_EQ(unmaps, 1U);
}

/* An answer of the lookup that is none of the three: a table not read. */
ATF_TC_WITHOUT_HEAD(unknown_lookup_answer_cannot_tell);
ATF_TC_BODY(unknown_lookup_answer_cannot_tell, tc)
{
	struct arm64_pcie_detection d;

	d = detect((enum acpi_table_lookup)LOOKUP_NOT_AN_ANSWER, &altra_table,
	    false);
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_UNKNOWN);
	ATF_CHECK_STREQ(d.reason, AMPERE_ALTRA_MCFG_UNREADABLE);
	ATF_CHECK_EQ(maps, 0U);
	ATF_CHECK_EQ(id_reads, 0U);
	ATF_CHECK_EQ(unmaps, 0U);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, identity_matches_at_full_width);
	ATF_TP_ADD_TC(tp, identity_every_byte_matters);
	ATF_TP_ADD_TC(tp, every_bridge_of_the_table_is_claimed);
	ATF_TP_ADD_TC(tp, bridges_get_the_altra_properties);
	ATF_TP_ADD_TC(tp, no_table_is_no_altra);
	ATF_TP_ADD_TC(tp, unreadable_lookup_cannot_tell);
	ATF_TP_ADD_TC(tp, found_but_unmappable_cannot_tell);
	ATF_TP_ADD_TC(tp, table_that_was_read_is_judged_and_unmapped);
	ATF_TP_ADD_TC(tp, unknown_lookup_answer_cannot_tell);
	return (atf_no_error());
}
