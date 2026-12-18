/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the Ampere Altra as a platform of the PCIe host bridge framework
 * (sys/dev/pci/platforms/ampere/altra/altra_pcie_host.h): each row of its
 * identity is a whole one, the machine is recognised from the MCFG table that
 * has it and from no other, every bridge of that table is claimed and gets the
 * platform's properties, and no other bridge does.  The framework's own
 * behaviour is tested with a made-up platform in pcie_mcfg_quirks_test.
 */

#include <sys/param.h>

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <atf-c.h>

#include "mcfg_fake_firmware.h"

#include <dev/pci/pcie_mcfg_detect.h>
#include <dev/pci/platforms/ampere/altra/altra_pcie_host.h>

/* The table of a machine that is not the platform's. */
static const struct fake_table other_table = { "OTHERS", "OTHER   " };

/* The platform as the kernel registers it, but for its detection. */
static const struct pcie_platform altra_platform = {
	PCIE_AMPERE_ALTRA_PLATFORM_FIELDS,
};
PCIE_PLATFORM(altra_platform);

/*
 * Every row is a whole identity, is recognised from a table with that
 * identity, which is unmapped once, and is claimed through the registration
 * with the platform's properties; the row of another machine is none of that.
 */
ATF_TC_WITHOUT_HEAD(every_row_of_the_platform_is_claimed_and_recognised);
ATF_TC_BODY(every_row_of_the_platform_is_claimed_and_recognised, tc)
{
	struct pcie_bridge_resolved r;
	struct pcie_bridge_id id;
	struct fake_table t;
	struct pcie_detection d;
	size_t i;

	ATF_REQUIRE(nitems(pcie_ampere_altra_ids) > 0);
	for (i = 0; i < nitems(pcie_ampere_altra_ids); i++) {
		/* The row is whole: each string fills the width of its field. */
		ATF_CHECK_EQ_MSG(strlen(pcie_ampere_altra_ids[i].oem_id),
		    (size_t)PCIE_OEM_ID_SIZE, "row %zu oem id", i);
		ATF_CHECK_EQ_MSG(strlen(pcie_ampere_altra_ids[i].oem_table_id),
		    (size_t)PCIE_OEM_TABLE_ID_SIZE, "row %zu table id", i);
		memset(&t, 0, sizeof(t));
		memcpy(t.oem_id, pcie_ampere_altra_ids[i].oem_id,
		    PCIE_OEM_ID_SIZE);
		memcpy(t.oem_table_id, pcie_ampere_altra_ids[i].oem_table_id,
		    PCIE_OEM_TABLE_ID_SIZE);
		ATF_CHECK_MSG(pcie_ampere_altra_match(t.oem_id,
		    t.oem_table_id), "row %zu", i);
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
		ATF_CHECK_STREQ(r.first_claim, PCIE_AMPERE_ALTRA_NAME);
		fake_firmware(ACPI_TABLE_LOOKUP_FOUND, &t, false);
		d = pcie_mcfg_detect_from(&fake_source,
		    pcie_ampere_altra_match);
		ATF_CHECK_EQ_MSG(d.verdict, PCIE_DETECT_YES, "row %zu", i);
		ATF_CHECK_EQ_MSG(unmaps, 1U, "row %zu", i);
	}
	ATF_CHECK(!pcie_ampere_altra_match(other_table.oem_id,
	    other_table.oem_table_id));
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

/* The platform's name is the platform's, and the console says nothing else. */
ATF_TC_WITHOUT_HEAD(platform_carries_its_own_name);
ATF_TC_BODY(platform_carries_its_own_name, tc)
{

	ATF_CHECK_STREQ(altra_platform.name, PCIE_AMPERE_ALTRA_NAME);
	ATF_CHECK(altra_platform.claims_bridge != NULL);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, every_row_of_the_platform_is_claimed_and_recognised);
	ATF_TP_ADD_TC(tp, platform_carries_its_own_name);
	return (atf_no_error());
}
