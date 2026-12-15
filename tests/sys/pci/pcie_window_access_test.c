/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the access column of the rule of the Device mappings of PCIe
 * windows (pcie_attr_rule.h): what a mapping that cannot write a window gets,
 * the attribute of the entry of a mapping, and the read view of a window that
 * shares its pages.
 */

#include <sys/param.h>

#include <stdint.h>

#include <atf-c.h>

#include <dev/pci/pcie_device_mappings.h>

#include "pcie_window_model.h"

/*
 * The access column of the rule: a mapping that cannot write a window asked
 * as write-combining gets the architecture's read attribute, and nothing
 * else changes with the access.
 */
ATF_TC_WITHOUT_HEAD(read_only_window_gets_the_read_attribute);
ATF_TC_BODY(read_only_window_gets_the_read_attribute, tc)
{

	ATF_CHECK_EQ(policy_access(HOLE_PA, WC, PCIE_ACCESS_READ_ONLY, false),
	    attrs.window_read);
	ATF_CHECK_EQ(policy_access(HOLE_PA, WC, PCIE_ACCESS_READ_ONLY, true),
	    attrs.window_read);
	/* And it is not the bulk attribute that a mapping that can write gets. */
	ATF_CHECK(attrs.window_read != attrs.device_bulk);
}

ATF_TC_WITHOUT_HEAD(read_write_window_stays_bulk);
ATF_TC_BODY(read_write_window_stays_bulk, tc)
{

	ATF_CHECK_EQ(policy_access(HOLE_PA, WC, PCIE_ACCESS_READ_WRITE, false),
	    BULK);
	ATF_CHECK_EQ(policy_access(HOLE_PA, WC, PCIE_ACCESS_READ_WRITE, true),
	    BULK);
}

/* A register mapping is never given the read attribute, whatever its access. */
ATF_TC_WITHOUT_HEAD(read_only_register_stays_device);
ATF_TC_BODY(read_only_register_stays_device, tc)
{
	static const int asked[] = { UC, WB, DEV, BULK, OTHER };
	static const int kernel[] = { DEV, WB, DEV, BULK, OTHER };
	static const int page[] = { DEV, DEV, DEV, BULK, OTHER };
	size_t i;

	for (i = 0; i < nitems(asked); i++) {
		ATF_CHECK_EQ_MSG(policy_access(HOLE_PA, asked[i],
		    PCIE_ACCESS_READ_ONLY, false), kernel[i],
		    "mapping, asked %d", asked[i]);
		ATF_CHECK_EQ_MSG(policy_access(HOLE_PA, asked[i],
		    PCIE_ACCESS_READ_ONLY, true), page[i],
		    "page, asked %d", asked[i]);
	}
}

/* RAM is asked for what it is, for either access. */
ATF_TC_WITHOUT_HEAD(read_only_ram_stays_as_asked);
ATF_TC_BODY(read_only_ram_stays_as_asked, tc)
{
	static const int asked[] = { UC, WC, WB, DEV, BULK, OTHER };
	size_t i;

	for (i = 0; i < nitems(asked); i++) {
		ATF_CHECK_EQ(policy_access(RAM_PA, asked[i],
		    PCIE_ACCESS_READ_ONLY, true), asked[i]);
		ATF_CHECK_EQ(policy_access(HIGH_RAM_PA, asked[i],
		    PCIE_ACCESS_READ_ONLY, false), asked[i]);
	}
}

/* A table with one non-gathering attribute has no read speed to win. */
ATF_TC_WITHOUT_HEAD(read_only_is_identity_on_a_collapsed_table);
ATF_TC_BODY(read_only_is_identity_on_a_collapsed_table, tc)
{
	static const struct pcie_attrs one = { .uncacheable = UC,
	    .write_combining = WC, .write_back = WB, .device = UC,
	    .device_bulk = UC, .device_np = UC, .window_read = UC };
	static const int asked[] = { UC, WC, WB, OTHER };
	size_t i;
	int w;

	for (i = 0; i < nitems(asked); i++)
		for (w = 0; w < 2; w++)
			ATF_CHECK_EQ(pcie_memattr_policy(&one, asked[i],
			    PCIE_ACCESS_READ_ONLY, false, w != 0),
			    pcie_memattr_policy(&one, asked[i],
			    PCIE_ACCESS_READ_WRITE, false, w != 0));
}

/*
 * The attribute of a page table entry, which is asked with the page's own
 * attribute and the access of the mapping: no range is looked at, because
 * the bulk attribute exists only on a page of a window.
 */
ATF_TC_WITHOUT_HEAD(read_only_memattr_without_a_range_lookup);
ATF_TC_BODY(read_only_memattr_without_a_range_lookup, tc)
{

	ATF_CHECK_EQ(pcie_pte_memattr(&attrs, BULK, PCIE_ACCESS_READ_ONLY),
	    attrs.window_read);
	ATF_CHECK_EQ(pcie_pte_memattr(&attrs, BULK, PCIE_ACCESS_READ_WRITE),
	    BULK);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, read_only_window_gets_the_read_attribute);
	ATF_TP_ADD_TC(tp, read_write_window_stays_bulk);
	ATF_TP_ADD_TC(tp, read_only_register_stays_device);
	ATF_TP_ADD_TC(tp, read_only_ram_stays_as_asked);
	ATF_TP_ADD_TC(tp, read_only_is_identity_on_a_collapsed_table);
	ATF_TP_ADD_TC(tp, read_only_memattr_without_a_range_lookup);
	return (atf_no_error());
}
