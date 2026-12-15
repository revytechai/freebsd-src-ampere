/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The pages that a pager gives a window without the rule: the device pager
 * hands the fictitious page the attribute of its object, and the LinuxKPI
 * pagers the attribute that the driver asked for (pgprot_noncached() is
 * uncacheable).  A driver that maps its registers uncached into a program,
 * with the right to write, makes the entry of such a page, which no pmap may
 * make with the attribute of the read view (pcie_device_mappings(4)): on
 * arm64 that attribute is the uncacheable one.
 */

#include "pcie_window_model.h"

/* What a pager gives a page of a window that registers live in. */
static const int pager_attrs[] = { UC };

/* A program may write the registers: the entry is Device, not the view. */
ATF_TC_WITHOUT_HEAD(pager_uncached_page_mapped_writable_is_allowed);
ATF_TC_BODY(pager_uncached_page_mapped_writable_is_allowed, tc)
{
	size_t i;

	for (i = 0; i < nitems(pager_attrs); i++)
		check_allowed(enter(pager_attrs[i], true));
}

ATF_TC_WITHOUT_HEAD(pager_uncached_page_mapped_writable_is_device);
ATF_TC_BODY(pager_uncached_page_mapped_writable_is_device, tc)
{
	size_t i;

	for (i = 0; i < nitems(pager_attrs); i++) {
		struct entry e = enter(pager_attrs[i], true);

		ATF_CHECK(e.writable);
		ATF_CHECK_EQ(e.attr, attrs.device);
	}
}

/* A mapping that cannot write the page keeps the read view: that is allowed. */
ATF_TC_WITHOUT_HEAD(pager_uncached_page_mapped_read_only_keeps_its_attribute);
ATF_TC_BODY(pager_uncached_page_mapped_read_only_keeps_its_attribute, tc)
{
	struct entry e = enter(UC, false);

	ATF_CHECK(!e.writable);
	ATF_CHECK_EQ(e.attr, attrs.window_read);
	check_allowed(e);
}

/* RAM and a range that a driver keeps are not windows: no entry changes. */
ATF_TC_WITHOUT_HEAD(pager_page_of_ram_or_kept_range_is_left_alone);
ATF_TC_BODY(pager_page_of_ram_or_kept_range_is_left_alone, tc)
{
	struct entry e = enter_page(UC, true, true);

	ATF_CHECK_EQ(e.attr, UC);
}

/* Every attribute that a pager gives a page: a writable entry is never the view. */
ATF_TC_WITHOUT_HEAD(pager_every_attribute_writable_is_allowed);
ATF_TC_BODY(pager_every_attribute_writable_is_allowed, tc)
{
	const int all[] = { UC, WC, WB, DEV, BULK, NP, OTHER };
	size_t i;

	for (i = 0; i < nitems(all); i++) {
		check_allowed(enter(all[i], true));
		check_allowed(enter(all[i], false));
		/* Only the attribute of the read view is ever changed. */
		if (all[i] != attrs.window_read)
			ATF_CHECK_EQ(enter(all[i], true).attr, all[i]);
	}
}

/* Where the read attribute is the bulk one (amd64's table) nothing changes. */
ATF_TC_WITHOUT_HEAD(pager_page_where_read_attribute_is_bulk_is_unchanged);
ATF_TC_BODY(pager_page_where_read_attribute_is_bulk_is_unchanged, tc)
{
	struct pcie_attrs one = {
		.uncacheable = UC, .write_combining = WC, .write_back = WB,
		.device = UC, .device_bulk = UC, .device_np = UC,
		.window_read = UC,
	};
	bool left_alone = false;

	ATF_CHECK_EQ(pcie_pte_write_memattr(&one, UC, page_left_alone,
	    &left_alone), UC);
}

/* The range is asked only for the attribute that can matter. */
static bool
must_not_be_asked(void *arg __unused)
{

	atf_tc_fail("the range was asked for an attribute that never changes");
	return (false);
}

ATF_TC_WITHOUT_HEAD(pager_range_is_not_asked_for_other_attributes);
ATF_TC_BODY(pager_range_is_not_asked_for_other_attributes, tc)
{
	const int others[] = { WC, WB, DEV, BULK, NP, OTHER };
	size_t i;

	for (i = 0; i < nitems(others); i++)
		ATF_CHECK_EQ(pcie_pte_write_memattr(&attrs, others[i],
		    must_not_be_asked, NULL), others[i]);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, pager_uncached_page_mapped_writable_is_allowed);
	ATF_TP_ADD_TC(tp, pager_uncached_page_mapped_writable_is_device);
	ATF_TP_ADD_TC(tp,
	    pager_uncached_page_mapped_read_only_keeps_its_attribute);
	ATF_TP_ADD_TC(tp, pager_page_of_ram_or_kept_range_is_left_alone);
	ATF_TP_ADD_TC(tp, pager_every_attribute_writable_is_allowed);
	ATF_TP_ADD_TC(tp,
	    pager_page_where_read_attribute_is_bulk_is_unchanged);
	ATF_TP_ADD_TC(tp, pager_range_is_not_asked_for_other_attributes);
	return (atf_no_error());
}
