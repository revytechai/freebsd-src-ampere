/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the matcher of the platform quirk registry: the table of
 * platforms, the identity of a platform, and what the registry makes of
 * it.  The matcher is a pure function, so it can be tested here exactly
 * as the kernel uses it.
 */

#include <sys/param.h>

#include <stdint.h>
#include <string.h>

#include <sys/platform_quirks.h>

#include <atf-c.h>

/* The identity of an Ampere Altra, as its ACPI MCFG table describes it. */
static void
altra_identity(struct platform_identity *id)
{

	memset(id, 0, sizeof(*id));
	id->match.kind = PMK_ACPI_OEM;
	memcpy(id->match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	memcpy(id->match.oem_id, "Ampere", PLATFORM_OEM_ID_SIZE);
	memcpy(id->match.oem_table_id, "Altra   ", PLATFORM_OEM_TABLE_ID_SIZE);
	id->match.oem_revision = 1;
}

/*
 * The registry knows the Ampere Altra, and says what it is and which
 * reference says so.
 */
ATF_TC_WITHOUT_HEAD(altra_matches);
ATF_TC_BODY(altra_matches, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	altra_identity(&id);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 1);
	ATF_CHECK_STREQ(r.name, "Ampere Altra");
	ATF_CHECK_STREQ(r.reference, "Ampere Altra erratum 82288 (PCIE_65)");
	/* The quirks of the row are the quirks of the platform. */
	ATF_CHECK_EQ(r.flags, PQ_ALTRA_32BIT_READS | PQ_ALTRA_MAPPINGS |
	    PQ_ALTRA_ALIGN_FIXUP);
	/* The platform needs its configuration space read in 32 bits. */
	ATF_CHECK((r.flags & PQ_PCIE_ECAM_32BIT_READS) != 0);
}

/*
 * The registry can tell a platform of a vendor it has a row for, whose
 * row did not match, from a platform of another vendor: the first is
 * named, so that the boot line can say that the firmware is a near miss.
 */
ATF_TC_WITHOUT_HEAD(near_miss_is_named);
ATF_TC_BODY(near_miss_is_named, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	/* The vendor of a row, another revision of its table. */
	altra_identity(&id);
	id.match.oem_revision = 2;
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.flags, PQ_QUIRK_NONE);
	ATF_REQUIRE(r.near_name != NULL);
	ATF_CHECK_STREQ(r.near_name, "Ampere Altra");

	/* A platform of another vendor is no near miss of any row. */
	memset(&id, 0, sizeof(id));
	id.match.kind = PMK_ACPI_OEM;
	memcpy(id.match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	memcpy(id.match.oem_id, "MRVL  ", PLATFORM_OEM_ID_SIZE);
	memcpy(id.match.oem_table_id, "CN9130  ", PLATFORM_OEM_TABLE_ID_SIZE);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.near_name, NULL);

	/* A platform that matches has no near miss to name. */
	altra_identity(&id);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 1);
	ATF_CHECK_EQ(r.near_name, NULL);
}

/*
 * A near miss is not a match: the fields are compared over their full
 * width, so a variant of the platform is not matched until it has been
 * verified on hardware and added to the registry.
 */
ATF_TC_WITHOUT_HEAD(near_misses_do_not_match);
ATF_TC_BODY(near_misses_do_not_match, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	/* Another table of the same platform. */
	altra_identity(&id);
	memcpy(id.match.signature, "FADT", PLATFORM_SIGNATURE_SIZE);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.flags, PQ_QUIRK_NONE);

	/* Another OEM id. */
	altra_identity(&id);
	memcpy(id.match.oem_id, "AmperE", PLATFORM_OEM_ID_SIZE);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);

	/* A table id that is not padded the way the table id is. */
	altra_identity(&id);
	memset(id.match.oem_table_id, 0, sizeof(id.match.oem_table_id));
	memcpy(id.match.oem_table_id, "Altra", 5);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);

	/* A table id with a different padding. */
	altra_identity(&id);
	memcpy(id.match.oem_table_id, "Altra  ", PLATFORM_OEM_TABLE_ID_SIZE);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);

	/* Another revision. */
	altra_identity(&id);
	id.match.oem_revision = 2;
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);

	/* A lower case OEM id is not the OEM id. */
	altra_identity(&id);
	memcpy(id.match.oem_id, "ampere", PLATFORM_OEM_ID_SIZE);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
}

/*
 * Another machine is not a match: the registry is not a list of the
 * machines it does not know.
 */
ATF_TC_WITHOUT_HEAD(other_machines_do_not_match);
ATF_TC_BODY(other_machines_do_not_match, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	memset(&id, 0, sizeof(id));
	id.match.kind = PMK_ACPI_OEM;
	memcpy(id.match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	memcpy(id.match.oem_id, "MRVL  ", PLATFORM_OEM_ID_SIZE);
	memcpy(id.match.oem_table_id, "CN9130  ", PLATFORM_OEM_TABLE_ID_SIZE);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.flags, PQ_QUIRK_NONE);
	ATF_CHECK_EQ(r.name, NULL);

	/* An identity of another kind does not match an ACPI row. */
	altra_identity(&id);
	id.match.kind = PMK_FDT_COMPAT;
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
}

/*
 * The device tree matcher: a row matches when one of the strings of the
 * "compatible" property is the string of the row, compared over its full
 * width.
 */
ATF_TC_WITHOUT_HEAD(fdt_matches_by_compatible);
ATF_TC_BODY(fdt_matches_by_compatible, tc)
{
	struct platform_match m;
	static const char prop[] = "ampere,altra\0";
	static const char list[] = "acme,board\0ampere,altra\0other\0";
	static const char other[] = "ampere,altra-v2\0";

	memset(&m, 0, sizeof(m));
	m.kind = PMK_FDT_COMPAT;
	strlcpy(m.compatible, "ampere,altra", sizeof(m.compatible));

	ATF_CHECK(platform_match_fdt_compat(&m, prop, sizeof(prop) - 1));
	ATF_CHECK(platform_match_fdt_compat(&m, list, sizeof(list) - 1));
	/* Not a prefix match: another board is another board. */
	ATF_CHECK(!platform_match_fdt_compat(&m, other, sizeof(other) - 1));
	/* An empty property matches nothing. */
	ATF_CHECK(!platform_match_fdt_compat(&m, "", 0));
	/* A row without a compatible string matches nothing. */
	memset(&m, 0, sizeof(m));
	m.kind = PMK_FDT_COMPAT;
	ATF_CHECK(!platform_match_fdt_compat(&m, prop, sizeof(prop) - 1));
}

/*
 * The SMBIOS matcher: the manufacturer and the product name are compared
 * over their full width.
 */
ATF_TC_WITHOUT_HEAD(smbios_matches_the_system);
ATF_TC_BODY(smbios_matches_the_system, tc)
{
	struct platform_match m;

	memset(&m, 0, sizeof(m));
	m.kind = PMK_SMBIOS;
	strlcpy(m.smbios_manufacturer, "Acme", sizeof(m.smbios_manufacturer));
	strlcpy(m.smbios_product, "Board", sizeof(m.smbios_product));

	ATF_CHECK(platform_match_smbios(&m, "Acme", "Board"));
	ATF_CHECK(!platform_match_smbios(&m, "acme", "Board"));
	ATF_CHECK(!platform_match_smbios(&m, "Acme", "Board 2"));
}

/*
 * The names of the quirks: the sysctls and the boot line show the names,
 * never the numbers.
 */
ATF_TC_WITHOUT_HEAD(quirk_names);
ATF_TC_BODY(quirk_names, tc)
{
	char buf[128];

	ATF_CHECK_STREQ(platform_quirk_name(PQ_PCIE_ECAM_32BIT_READS),
	    "pcie_ecam_32bit_reads");
	ATF_CHECK_STREQ(platform_quirk_name(PQ_PCIE_DEVICE_MAPPINGS),
	    "pcie_device_mappings");
	ATF_CHECK_STREQ(platform_quirk_name(PQ_ALIGN_FIXUP), "align_fixup");
	ATF_CHECK_EQ(platform_quirk_name(PQ_QUIRK_NONE), NULL);

	platform_quirk_flags_format(PQ_PCIE_ECAM_32BIT_READS |
	    PQ_PCIE_DEVICE_MAPPINGS | PQ_ALIGN_FIXUP, buf, sizeof(buf));
	ATF_CHECK_STREQ(buf, "pcie_ecam_32bit_reads pcie_device_mappings "
	    "align_fixup");

	/* One quirk on its own. */
	platform_quirk_flags_format(PQ_ALIGN_FIXUP, buf, sizeof(buf));
	ATF_CHECK_STREQ(buf, "align_fixup");

	/* No quirk at all. */
	platform_quirk_flags_format(PQ_QUIRK_NONE, buf, sizeof(buf));
	ATF_CHECK_STREQ(buf, "");
}

/*
 * A platform that needs more than one fix has one row per fix: the
 * registry gives the union of the flags of the rows that match, and the
 * name and the reference of the first row that matches.
 */
ATF_TC_WITHOUT_HEAD(the_rows_of_one_platform);
ATF_TC_BODY(the_rows_of_one_platform, tc)
{
	static const struct platform_quirk_entry table[] = {
		{
			.match = {
				.kind = PMK_ACPI_OEM,
				.signature = "MCFG",
				.oem_id = "Ampere",
				.oem_table_id = "Altra   ",
				.oem_revision = 1,
			},
			.name = "Ampere Altra",
			.flags = PQ_PCIE_ECAM_32BIT_READS,
			.reference = "Ampere Altra erratum 82288 (PCIE_65)",
		},
		{
			.match = {
				.kind = PMK_ACPI_OEM,
				.signature = "MCFG",
				.oem_id = "Ampere",
				.oem_table_id = "Altra   ",
				.oem_revision = 1,
			},
			.name = "Ampere Altra",
			.flags = PQ_PCIE_DEVICE_MAPPINGS | PQ_ALIGN_FIXUP,
			.reference = "Ampere Altra erratum 82288 (PCIE_65)",
		},
	};
	struct platform_quirk_result r;
	struct platform_identity id;
	char buf[256];

	altra_identity(&id);
	platform_quirk_lookup_in(table, nitems(table), &id, &r);
	ATF_CHECK_EQ(r.matched, 1);
	ATF_CHECK_EQ(r.flags, PQ_PCIE_ECAM_32BIT_READS |
	    PQ_PCIE_DEVICE_MAPPINGS | PQ_ALIGN_FIXUP);
	ATF_CHECK_STREQ(r.name, "Ampere Altra");
	ATF_CHECK_STREQ(r.reference, "Ampere Altra erratum 82288 (PCIE_65)");

	/* The value of the sysctl: the names, or "none". */
	platform_quirks_flags_value(r.flags, 1, buf, sizeof(buf));
	ATF_CHECK_STREQ(buf, "pcie_ecam_32bit_reads pcie_device_mappings "
	    "align_fixup");
	platform_quirks_flags_value(PQ_QUIRK_NONE, 1, buf, sizeof(buf));
	ATF_CHECK_STREQ(buf, "none");
	/* Before the decision there is nothing to show. */
	platform_quirks_flags_value(PQ_SAFETY_FLAGS, 0, buf, sizeof(buf));
	ATF_CHECK_STREQ(buf, "undecided");
}

/* CPD-OFF -- the ATF test list is the same boilerplate in every test file */
/*
 * The owner's decision: a near miss gets no quirk, whatever it is a near
 * miss of.  A firmware that changes its OEM revision, its OEM table id or
 * its OEM id is not matched, has no flag in effect, and is named, so that
 * the boot line can say where to look.
 */
ATF_TC_WITHOUT_HEAD(a_near_miss_gets_no_quirk);
ATF_TC_BODY(a_near_miss_gets_no_quirk, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	altra_identity(&id);
	id.match.oem_revision = 2;
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.flags, PQ_QUIRK_NONE);
	ATF_REQUIRE(r.near_name != NULL);
	ATF_CHECK_STREQ(r.near_name, "Ampere Altra");

	altra_identity(&id);
	memcpy(id.match.oem_table_id, "Altra2  ", PLATFORM_OEM_TABLE_ID_SIZE);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.flags, PQ_QUIRK_NONE);
	ATF_CHECK(r.near_name != NULL);
}

/*
 * Every row that is recognised by ACPI OEM fields is spelled at the full
 * width of the table header, because the matcher compares the full width:
 * a shorter field would never match the padded header, and nothing would
 * say so.  Each field is exactly as long as its width, and the matcher
 * agrees: a row matches the header made of its own fields.
 */
ATF_TC_WITHOUT_HEAD(rows_are_spelled_at_full_width);
ATF_TC_BODY(rows_are_spelled_at_full_width, tc)
{
	const struct platform_quirk_entry *table;
	struct platform_identity id;
	size_t count, i;

	table = platform_quirk_table(&count);
	ATF_REQUIRE(count > 0);
	for (i = 0; i < count; i++) {
		const struct platform_match *m = &table[i].match;

		ATF_CHECK(table[i].name != NULL);
		if (m->kind != PMK_ACPI_OEM)
			continue;
		ATF_CHECK_EQ(strlen(m->signature), PLATFORM_SIGNATURE_SIZE);
		ATF_CHECK_EQ(strlen(m->oem_id), PLATFORM_OEM_ID_SIZE);
		ATF_CHECK_EQ(strlen(m->oem_table_id),
		    PLATFORM_OEM_TABLE_ID_SIZE);
		memset(&id, 0, sizeof(id));
		id.match = *m;
		ATF_CHECK(platform_identity_matches(m, &id));
	}
}

/*
 * A row spelled short, as the helper above would refuse it, never matches
 * the padded header: the check above is what makes that a build-time
 * error and not a silent one.
 */
ATF_TC_WITHOUT_HEAD(a_short_row_never_matches);
ATF_TC_BODY(a_short_row_never_matches, tc)
{
	struct platform_match row;
	struct platform_identity id;

	altra_identity(&id);
	memset(&row, 0, sizeof(row));
	row.kind = PMK_ACPI_OEM;
	memcpy(row.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	memcpy(row.oem_id, "Ampere", PLATFORM_OEM_ID_SIZE);
	memcpy(row.oem_table_id, "Altra", sizeof("Altra"));
	row.oem_revision = 1;
	ATF_CHECK(strlen(row.oem_table_id) < PLATFORM_OEM_TABLE_ID_SIZE);
	ATF_CHECK(!platform_identity_matches(&row, &id));
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, altra_matches);
	ATF_TP_ADD_TC(tp, near_miss_is_named);
	ATF_TP_ADD_TC(tp, near_misses_do_not_match);
	ATF_TP_ADD_TC(tp, other_machines_do_not_match);
	ATF_TP_ADD_TC(tp, fdt_matches_by_compatible);
	ATF_TP_ADD_TC(tp, smbios_matches_the_system);
	ATF_TP_ADD_TC(tp, quirk_names);
	ATF_TP_ADD_TC(tp, the_rows_of_one_platform);
	ATF_TP_ADD_TC(tp, a_near_miss_gets_no_quirk);
	ATF_TP_ADD_TC(tp, rows_are_spelled_at_full_width);
	ATF_TP_ADD_TC(tp, a_short_row_never_matches);
	return (atf_no_error());
}
/* CPD-ON */
