/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the quirk of the PCIe host bridge of the Ampere Altra: the
 * platform needs its PCIe configuration space read as aligned 32-bit reads,
 * and the boot line says so.  The row is registered by
 * sys/arm64/ampere/altra/altra_pcie_host.c, which this program links.
 */

#include <sys/param.h>

#include <string.h>

#include <sys/platform_quirks.h>

#include <arm64/ampere/altra/altra_platform.h>

#include <atf-c.h>

/*
 * The identity of the Altra is pinned by the tests of its identity; here
 * it is what the platform registers.
 */
static void
altra_identity(struct platform_identity *id)
{

	memset(id, 0, sizeof(*id));
	id->match = altra_platform.match;
}

/* The platform needs its configuration space read in 32 bits. */
ATF_TC_WITHOUT_HEAD(altra_needs_the_ecam_reads);
ATF_TC_BODY(altra_needs_the_ecam_reads, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	altra_identity(&id);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 1);
	ATF_CHECK((r.flags & PQ_PCIE_ECAM_32BIT_READS) != 0);
	ATF_CHECK_STREQ(r.reference, "Ampere Altra erratum 82288 (PCIE_65)");
}

/* A near miss of the platform gets no 32-bit read. */
ATF_TC_WITHOUT_HEAD(altra_near_miss_gets_no_ecam_reads);
ATF_TC_BODY(altra_near_miss_gets_no_ecam_reads, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	altra_identity(&id);
	id.match.oem_revision += 1;
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.flags & PQ_PCIE_ECAM_32BIT_READS, 0);
}

/* The boot line names the quirk and the erratum. */
ATF_TC_WITHOUT_HEAD(altra_boot_line_names_the_ecam_reads);
ATF_TC_BODY(altra_boot_line_names_the_ecam_reads, tc)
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
	ATF_CHECK(strstr(msg, "pcie_ecam_32bit_reads") != NULL);
	ATF_CHECK(strstr(msg, "(Ampere Altra erratum 82288 (PCIE_65))") !=
	    NULL);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, altra_needs_the_ecam_reads);
	ATF_TP_ADD_TC(tp, altra_near_miss_gets_no_ecam_reads);
	ATF_TP_ADD_TC(tp, altra_boot_line_names_the_ecam_reads);
	return (atf_no_error());
}
