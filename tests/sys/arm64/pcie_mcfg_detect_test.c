/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the recognition of a machine from the identity of its MCFG table
 * (pcie_mcfg_detect.h).  The platforms here are made up: each tells itself
 * from its own identifiers with a compare of its own, registers the way a
 * platform file does, and shares nothing but the framework, so a platform
 * that is recognised this way adds nothing to the framework.  The firmware is
 * made up as well (mcfg_fake_firmware.h).
 */

#include <sys/param.h>

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <atf-c.h>

#include "pcie_mcfg_detect.h"
#include "mcfg_fake_firmware.h"

/* The tables of two made-up machines, and of a third that nobody knows. */
static const struct fake_table alpha_table = { "ALPHA ", "ALPHA-1 " };
static const struct fake_table beta_table = { "BETA  ", "BETA-2  " };
static const struct fake_table other_table = { "OTHERS", "OTHER   " };

/*
 * The first platform is told by both identifiers at full width, the second
 * by the OEM ID alone: each compare is its own, and the framework is given it.
 */
static u_int alpha_compares, beta_compares;

static bool
alpha_match(const char *oem_id, const char *oem_table_id)
{

	alpha_compares++;
	return (memcmp(oem_id, alpha_table.oem_id, ARM64_PCIE_OEM_ID_SIZE) ==
	    0 && memcmp(oem_table_id, alpha_table.oem_table_id,
	    ARM64_PCIE_OEM_TABLE_ID_SIZE) == 0);
}

static bool
beta_match(const char *oem_id, const char *oem_table_id __unused)
{

	beta_compares++;
	return (memcmp(oem_id, beta_table.oem_id, ARM64_PCIE_OEM_ID_SIZE) ==
	    0);
}

static struct arm64_pcie_detection
alpha_detect(void)
{

	return (arm64_pcie_mcfg_detect_from(&fake_source, alpha_match));
}

static struct arm64_pcie_detection
beta_detect(void)
{

	return (arm64_pcie_mcfg_detect_from(&fake_source, beta_match));
}

/* Both ask for Device mappings of their windows, so each can claim a machine. */
static const struct arm64_pcie_platform alpha_platform = {
	.name = "Alpha Machine",
	.detect = alpha_detect,
	.props = { .windows = ARM64_PCIE_WINDOWS_DEVICE },
};
ARM64_PCIE_PLATFORM(alpha_platform);

static const struct arm64_pcie_platform beta_platform = {
	.name = "Beta Machine",
	.detect = beta_detect,
	.props = { .windows = ARM64_PCIE_WINDOWS_DEVICE },
};
ARM64_PCIE_PLATFORM(beta_platform);

/* Sets the firmware and forgets what the two compares were asked. */
static void
firmware(enum acpi_table_lookup answer, const struct fake_table *t,
    bool map_fails)
{

	fake_firmware(answer, t, map_fails);
	alpha_compares = beta_compares = 0;
}

/* A table that was read is the platform's or not, by the platform's compare. */
ATF_TC_WITHOUT_HEAD(each_platform_is_told_by_its_own_compare);
ATF_TC_BODY(each_platform_is_told_by_its_own_compare, tc)
{
	struct arm64_pcie_detection d;

	firmware(ACPI_TABLE_LOOKUP_FOUND, &alpha_table, false);
	d = alpha_detect();
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_YES);
	ATF_CHECK(d.reason == NULL);
	d = beta_detect();
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_NO);
	ATF_CHECK(d.reason == NULL);

	firmware(ACPI_TABLE_LOOKUP_FOUND, &beta_table, false);
	d = alpha_detect();
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_NO);
	d = beta_detect();
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_YES);

	firmware(ACPI_TABLE_LOOKUP_FOUND, &other_table, false);
	ATF_CHECK_EQ(alpha_detect().verdict, ARM64_PCIE_DETECT_NO);
	ATF_CHECK_EQ(beta_detect().verdict, ARM64_PCIE_DETECT_NO);
}

/*
 * The compare is what the platform wrote and nothing else: the second
 * platform looks at the OEM ID alone, so a table of its ID with another table
 * ID is its machine, and the first platform's table ID with another OEM ID is
 * not the first's.
 */
ATF_TC_WITHOUT_HEAD(the_compare_decides_what_is_looked_at);
ATF_TC_BODY(the_compare_decides_what_is_looked_at, tc)
{
	static const struct fake_table beta_other_id =
	    { "BETA  ", "SOMETHNG" };
	static const struct fake_table alpha_other_oem =
	    { "OTHERS", "ALPHA-1 " };

	firmware(ACPI_TABLE_LOOKUP_FOUND, &beta_other_id, false);
	ATF_CHECK_EQ(beta_detect().verdict, ARM64_PCIE_DETECT_YES);
	ATF_CHECK_EQ(alpha_detect().verdict, ARM64_PCIE_DETECT_NO);
	firmware(ACPI_TABLE_LOOKUP_FOUND, &alpha_other_oem, false);
	ATF_CHECK_EQ(alpha_detect().verdict, ARM64_PCIE_DETECT_NO);
	ATF_CHECK_EQ(beta_detect().verdict, ARM64_PCIE_DETECT_NO);
}

/* The compare is given the two identifiers that the table carries, once. */
ATF_TC_WITHOUT_HEAD(compare_is_asked_once_with_the_table_read);
ATF_TC_BODY(compare_is_asked_once_with_the_table_read, tc)
{

	firmware(ACPI_TABLE_LOOKUP_FOUND, &alpha_table, false);
	(void)alpha_detect();
	ATF_CHECK_EQ(alpha_compares, 1U);
	ATF_CHECK_EQ(beta_compares, 0U);
	ATF_CHECK_EQ(id_reads, 1U);
	/* It was the table that the lookup found that was mapped. */
	ATF_CHECK_EQ(lookups, 1U);
	ATF_CHECK_STREQ(asked_signature, MCFG_SIGNATURE);
	ATF_CHECK_EQ(maps, 1U);
	ATF_CHECK_EQ(mapped_pa, (uint64_t)FAKE_TABLE_PA);
	ATF_CHECK_STREQ(mapped_signature, MCFG_SIGNATURE);
}

/* A table that was mapped is unmapped once, whichever way the compare goes. */
ATF_TC_WITHOUT_HEAD(table_that_was_read_is_unmapped_once);
ATF_TC_BODY(table_that_was_read_is_unmapped_once, tc)
{

	firmware(ACPI_TABLE_LOOKUP_FOUND, &alpha_table, false);
	(void)alpha_detect();
	ATF_CHECK_EQ(unmaps, 1U);
	firmware(ACPI_TABLE_LOOKUP_FOUND, &other_table, false);
	(void)alpha_detect();
	ATF_CHECK_EQ(unmaps, 1U);
	(void)beta_detect();
	ATF_CHECK_EQ(unmaps, 2U);
}

/* No MCFG table is nobody's machine, and nothing is mapped or compared. */
ATF_TC_WITHOUT_HEAD(no_table_is_nobodys_machine);
ATF_TC_BODY(no_table_is_nobodys_machine, tc)
{
	struct arm64_pcie_detection d;

	firmware(ACPI_TABLE_LOOKUP_ABSENT, &alpha_table, false);
	d = alpha_detect();
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_NO);
	ATF_CHECK(d.reason == NULL);
	ATF_CHECK_EQ(beta_detect().verdict, ARM64_PCIE_DETECT_NO);
	ATF_CHECK_EQ(maps, 0U);
	ATF_CHECK_EQ(id_reads, 0U);
	ATF_CHECK_EQ(unmaps, 0U);
	ATF_CHECK_EQ(alpha_compares, 0U);
	ATF_CHECK_EQ(beta_compares, 0U);
}

/*
 * A table that the firmware lists and that cannot be looked up, mapped, or
 * answered with one of the three answers of the lookup, is a machine that
 * cannot be told, in words that name no platform and say where to look.
 */
ATF_TC_WITHOUT_HEAD(unreadable_table_cannot_tell_for_every_platform);
ATF_TC_BODY(unreadable_table_cannot_tell_for_every_platform, tc)
{
	struct arm64_pcie_detection d;

	firmware(ACPI_TABLE_LOOKUP_UNREADABLE, &alpha_table, false);
	d = alpha_detect();
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_UNKNOWN);
	ATF_REQUIRE(d.reason != NULL);
	ATF_CHECK_STREQ(d.reason, ARM64_PCIE_MCFG_UNREADABLE);
	ATF_CHECK(strstr(d.reason, "MCFG") != NULL);
	ATF_CHECK(strstr(d.reason, "acpidump(8)") != NULL);
	ATF_CHECK(strstr(d.reason, "Alpha") == NULL);
	ATF_CHECK(strstr(d.reason, "Beta") == NULL);
	ATF_CHECK_EQ(beta_detect().verdict, ARM64_PCIE_DETECT_UNKNOWN);
	ATF_CHECK_EQ(maps, 0U);
	ATF_CHECK_EQ(id_reads, 0U);
	ATF_CHECK_EQ(alpha_compares, 0U);
	ATF_CHECK_EQ(beta_compares, 0U);

	firmware((enum acpi_table_lookup)LOOKUP_NOT_AN_ANSWER, &alpha_table,
	    false);
	d = beta_detect();
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_UNKNOWN);
	ATF_CHECK_STREQ(d.reason, ARM64_PCIE_MCFG_UNREADABLE);
	ATF_CHECK_EQ(maps, 0U);
	ATF_CHECK_EQ(beta_compares, 0U);

	/* Found, and then not mappable: nothing to unmap, nothing compared. */
	firmware(ACPI_TABLE_LOOKUP_FOUND, &alpha_table, true);
	d = alpha_detect();
	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_UNKNOWN);
	ATF_CHECK_STREQ(d.reason, ARM64_PCIE_MCFG_UNREADABLE);
	ATF_CHECK_EQ(maps, 1U);
	ATF_CHECK_EQ(mapped_pa, (uint64_t)FAKE_TABLE_PA);
	ATF_CHECK_EQ(id_reads, 0U);
	ATF_CHECK_EQ(unmaps, 0U);
	ATF_CHECK_EQ(alpha_compares, 0U);
}

/*
 * Both platforms registered, asked as the boot asks: the machine is the one
 * that its table says, claimed by that platform alone; another table is
 * nobody's; a table that cannot be read is told with its reason, once.
 */
ATF_TC_WITHOUT_HEAD(machine_scan_over_two_platforms);
ATF_TC_BODY(machine_scan_over_two_platforms, tc)
{
	struct arm64_pcie_machine m;

	firmware(ACPI_TABLE_LOOKUP_FOUND, &alpha_table, false);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 1U);
	ATF_CHECK_STREQ(m.first_claim, alpha_platform.name);
	ATF_CHECK(m.cannot_tell == NULL);
	ATF_CHECK_EQ(alpha_compares, 1U);
	ATF_CHECK_EQ(beta_compares, 1U);
	ATF_CHECK_EQ(maps, 2U);
	ATF_CHECK_EQ(unmaps, 2U);

	firmware(ACPI_TABLE_LOOKUP_FOUND, &beta_table, false);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 1U);
	ATF_CHECK_STREQ(m.first_claim, beta_platform.name);

	firmware(ACPI_TABLE_LOOKUP_FOUND, &other_table, false);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 0U);
	ATF_CHECK(m.first_claim == NULL);
	ATF_CHECK(m.cannot_tell == NULL);

	firmware(ACPI_TABLE_LOOKUP_ABSENT, &alpha_table, false);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 0U);
	ATF_CHECK(m.cannot_tell == NULL);

	firmware(ACPI_TABLE_LOOKUP_UNREADABLE, &alpha_table, false);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 0U);
	ATF_CHECK_STREQ(m.cannot_tell, ARM64_PCIE_MCFG_UNREADABLE);
}

/* The words of the reason are one text, shared by every platform. */
ATF_TC_WITHOUT_HEAD(reason_is_the_frameworks_own);
ATF_TC_BODY(reason_is_the_frameworks_own, tc)
{
	struct arm64_pcie_detection d = arm64_pcie_mcfg_cannot_tell();

	ATF_CHECK_EQ(d.verdict, ARM64_PCIE_DETECT_UNKNOWN);
	ATF_CHECK_STREQ(d.reason, ARM64_PCIE_MCFG_UNREADABLE);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, each_platform_is_told_by_its_own_compare);
	ATF_TP_ADD_TC(tp, the_compare_decides_what_is_looked_at);
	ATF_TP_ADD_TC(tp, compare_is_asked_once_with_the_table_read);
	ATF_TP_ADD_TC(tp, table_that_was_read_is_unmapped_once);
	ATF_TP_ADD_TC(tp, no_table_is_nobodys_machine);
	ATF_TP_ADD_TC(tp, unreadable_table_cannot_tell_for_every_platform);
	ATF_TP_ADD_TC(tp, machine_scan_over_two_platforms);
	ATF_TP_ADD_TC(tp, reason_is_the_frameworks_own);
	return (atf_no_error());
}
