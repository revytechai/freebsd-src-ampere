/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the identity of the Ampere Altra in the platform quirk
 * registry: what the registry makes of the identity that the MCFG table of
 * the platform gives, of the firmware that is a near miss of it, and of
 * other machines.  The identity is registered by the files of the platform
 * (sys/arm64/ampere/altra/), which this program links.
 */

#include <sys/param.h>

#include <string.h>

#include <sys/platform_quirks.h>

#include <arm64/ampere/altra/altra_platform.h>

#include <atf-c.h>

/*
 * The identity of an Ampere Altra, as its ACPI MCFG table describes it.  The
 * bytes are spelled here, and not taken from the names that the platform
 * uses, so that the test pins what the hardware reports: a change to the
 * identity of the platform makes it fail.
 */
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

/* The registry knows the Altra, and says what it is and why. */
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
}

/* The identity is spelled at the full width of the table header. */
ATF_TC_WITHOUT_HEAD(altra_identity_is_spelled_at_full_width);
ATF_TC_BODY(altra_identity_is_spelled_at_full_width, tc)
{
	const struct platform_match *m = &altra_platform.match;

	ATF_CHECK_EQ(m->kind, PMK_ACPI_OEM);
	ATF_CHECK_EQ(strlen(m->signature), PLATFORM_SIGNATURE_SIZE);
	ATF_CHECK_EQ(strlen(m->oem_id), PLATFORM_OEM_ID_SIZE);
	ATF_CHECK_EQ(strlen(m->oem_table_id), PLATFORM_OEM_TABLE_ID_SIZE);
}

/*
 * A firmware that changes the OEM revision, the OEM table id or the OEM id
 * is not the Altra of the registry: it is named as a near miss, and gets
 * no quirk.
 */
ATF_TC_WITHOUT_HEAD(altra_near_miss_is_named);
ATF_TC_BODY(altra_near_miss_is_named, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	altra_identity(&id);
	id.match.oem_revision = 2;
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.flags, PQ_QUIRK_NONE);
	ATF_CHECK_EQ(r.reference, NULL);
	ATF_REQUIRE(r.near_name != NULL);
	ATF_CHECK_STREQ(r.near_name, "Ampere Altra");

	altra_identity(&id);
	memcpy(id.match.oem_table_id, "Altra2  ", PLATFORM_OEM_TABLE_ID_SIZE);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.flags, PQ_QUIRK_NONE);
	ATF_CHECK(r.near_name != NULL);

	altra_identity(&id);
	memcpy(id.match.oem_id, "ampere", PLATFORM_OEM_ID_SIZE);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.near_name, NULL);
}

/* A machine of another vendor is neither matched nor a near miss. */
ATF_TC_WITHOUT_HEAD(altra_other_machines_do_not_match);
ATF_TC_BODY(altra_other_machines_do_not_match, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	altra_identity(&id);
	memcpy(id.match.oem_id, "MRVL  ", PLATFORM_OEM_ID_SIZE);
	memcpy(id.match.oem_table_id, "CN9130  ", PLATFORM_OEM_TABLE_ID_SIZE);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.flags, PQ_QUIRK_NONE);
	ATF_CHECK_EQ(r.near_name, NULL);
}

/*
 * The boot line names the platform and the erratum, whichever fixes are
 * in the kernel: the line of the quirks that are there is checked by the
 * tests of the domain of each fix.
 */
ATF_TC_WITHOUT_HEAD(altra_boot_line_names_the_platform);
ATF_TC_BODY(altra_boot_line_names_the_platform, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;
	char buf[512];
	const char *msg;

	altra_identity(&id);
	platform_quirk_lookup(&id, &r);
	msg = platform_quirks_boot_message(PQ_REASON_MATCHED, r.name, r.flags,
	    r.reference, r.near_name, 0, buf, sizeof(buf));
	ATF_REQUIRE(msg != NULL);
	ATF_CHECK(strstr(msg, "platform: Ampere Altra: ") == msg);
	ATF_CHECK(strstr(msg, "Ampere Altra erratum 82288 (PCIE_65)") != NULL);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, altra_matches);
	ATF_TP_ADD_TC(tp, altra_identity_is_spelled_at_full_width);
	ATF_TP_ADD_TC(tp, altra_near_miss_is_named);
	ATF_TP_ADD_TC(tp, altra_other_machines_do_not_match);
	ATF_TP_ADD_TC(tp, altra_boot_line_names_the_platform);
	return (atf_no_error());
}
