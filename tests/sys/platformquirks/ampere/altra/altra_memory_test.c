/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the memory quirks of the Ampere Altra: the forced device
 * mappings and the alignment fault fixup, and the device windows of the
 * platform.  The row is registered by sys/arm64/ampere/altra/altra_memory.c,
 * which this program links.  The addresses of the windows are spelled here,
 * so that the test pins what the platform has.
 */

#include <sys/param.h>

#include <string.h>

#include <sys/platform_quirks.h>

#include <arm64/ampere/altra/altra_platform.h>

#include <atf-c.h>

/* The identity of the Altra is what the platform registers. */
static void
memory_identity(struct platform_identity *id)
{

	memset(id, 0, sizeof(*id));
	id->match = altra_platform.match;
}

/* The platform needs the forced mappings and the fixup. */
ATF_TC_WITHOUT_HEAD(altra_needs_the_memory_quirks);
ATF_TC_BODY(altra_needs_the_memory_quirks, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	memory_identity(&id);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 1);
	ATF_CHECK((r.flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK((r.flags & PQ_ALIGN_FIXUP) != 0);
	ATF_CHECK_STREQ(r.reference, "Ampere Altra erratum 82288 (PCIE_65)");
}

/* The device windows: below 2 GiB and the two high windows. */
ATF_TC_WITHOUT_HEAD(altra_device_windows);
ATF_TC_BODY(altra_device_windows, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	memory_identity(&id);
	platform_quirk_lookup(&id, &r);
	ATF_REQUIRE(r.windows != NULL);
	ATF_REQUIRE_EQ(r.nwindows, 3);
	ATF_CHECK_EQ(r.windows[0].start, 0);
	ATF_CHECK_EQ(r.windows[0].end, 0x80000000UL);
	ATF_CHECK_EQ(r.windows[1].start, 0x200000000000UL);
	ATF_CHECK_EQ(r.windows[1].end, 0x400000000000UL);
	ATF_CHECK_EQ(r.windows[2].start, 0x600000000000UL);
	ATF_CHECK_EQ(r.windows[2].end, 0x800000000000UL);
}

/* A near miss of the platform gets no quirk and no window. */
ATF_TC_WITHOUT_HEAD(altra_near_miss_gets_no_memory_quirks);
ATF_TC_BODY(altra_near_miss_gets_no_memory_quirks, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	memory_identity(&id);
	id.match.oem_revision += 1;
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.flags & (PQ_PCIE_DEVICE_MAPPINGS | PQ_ALIGN_FIXUP), 0);
	ATF_CHECK_EQ(r.windows, NULL);
}

/* The boot line names the platform, the quirks and the erratum. */
ATF_TC_WITHOUT_HEAD(altra_boot_line_names_the_memory_quirks);
ATF_TC_BODY(altra_boot_line_names_the_memory_quirks, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;
	char buf[512];

	memory_identity(&id);
	platform_quirk_lookup(&id, &r);
	ATF_REQUIRE(platform_quirks_boot_message(PQ_REASON_MATCHED, r.name,
	    r.flags, r.reference, r.near_name, 0, buf, sizeof(buf)) == buf);
	ATF_CHECK(strstr(buf, "platform: Ampere Altra: ") == buf);
	ATF_CHECK(strstr(buf, "pcie_device_mappings align_fixup (Ampere Altra "
	    "erratum 82288 (PCIE_65))") != NULL);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, altra_needs_the_memory_quirks);
	ATF_TP_ADD_TC(tp, altra_device_windows);
	ATF_TP_ADD_TC(tp, altra_near_miss_gets_no_memory_quirks);
	ATF_TP_ADD_TC(tp, altra_boot_line_names_the_memory_quirks);
	return (atf_no_error());
}
