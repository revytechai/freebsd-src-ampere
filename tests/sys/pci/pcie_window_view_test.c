/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the entry of a mapping of a window and its read view
 * (pcie_attr_rule.h): the attribute of the entry for the access of the
 * mapping, and the read view of a window that shares its pages.
 */

#include <sys/param.h>

#include <stdint.h>

#include <atf-c.h>

#include <dev/pci/pcie_device_mappings.h>

/* Every mapping of these tests can write, unless a test says it cannot. */
#define	ACC_RW	PCIE_ACCESS_READ_WRITE

#include "pcie_window_model.h"

/* Every other attribute is the page's own, for either access. */
ATF_TC_WITHOUT_HEAD(pte_memattr_is_identity_but_for_bulk);
ATF_TC_BODY(pte_memattr_is_identity_but_for_bulk, tc)
{
	int attr;

	for (attr = 0; attr <= OTHER + 1; attr++) {
		if (attr == BULK)
			continue;
		ATF_CHECK_EQ(pcie_pte_memattr(&attrs, attr,
		    PCIE_ACCESS_READ_ONLY), attr);
		ATF_CHECK_EQ(pcie_pte_memattr(&attrs, attr,
		    PCIE_ACCESS_READ_WRITE), attr);
	}
}

/*
 * The invariant that the pmaps rest on: the read attribute never goes to a
 * mapping that can write.  Its own table, in which the read attribute is a
 * value that no other attribute has, so that it cannot be mistaken.
 */
ATF_TC_WITHOUT_HEAD(pcie_pte_memattr_never_pairs_read_with_write);
ATF_TC_BODY(pcie_pte_memattr_never_pairs_read_with_write, tc)
{
	enum { READ_VIEW = 8 };
	static const struct pcie_attrs own = { .uncacheable = UC,
	    .write_combining = WC, .write_back = WB, .device = DEV,
	    .device_bulk = BULK, .device_np = NP, .window_read = READ_VIEW };
	int attr;

	for (attr = 0; attr <= READ_VIEW + 1; attr++) {
		/* The read attribute comes only of a bulk page, read-only. */
		ATF_CHECK_EQ(pcie_pte_memattr(&own, attr,
		    PCIE_ACCESS_READ_ONLY) == READ_VIEW,
		    attr == BULK || attr == READ_VIEW);
		/* A mapping that can write gets only what its page had. */
		ATF_CHECK_EQ(pcie_pte_memattr(&own, attr,
		    PCIE_ACCESS_READ_WRITE), attr);
		/* And the rule never makes it for a mapping that can write. */
		ATF_CHECK(pcie_memattr_policy(&own, attr, ACC_RW, false,
		    true) != READ_VIEW || attr == READ_VIEW);
	}
}

/* The two readings of a mapping's permission. */
ATF_TC_WITHOUT_HEAD(access_follows_the_permission);
ATF_TC_BODY(access_follows_the_permission, tc)
{

	ATF_CHECK_EQ(pcie_access_of(false), PCIE_ACCESS_READ_ONLY);
	ATF_CHECK_EQ(pcie_access_of(true), PCIE_ACCESS_READ_WRITE);
}

/*
 * A window gets the read view without question if the pages of the mapping
 * are the window's own: base and length are whole pages.  One that does not
 * fill its pages shares them with a neighbour.
 */
ATF_TC_WITHOUT_HEAD(window_fits_pages);
ATF_TC_BODY(window_fits_pages, tc)
{

	ATF_CHECK(pcie_window_fits_pages(0x40000000UL, PAGE));
	ATF_CHECK(pcie_window_fits_pages(0x40000000UL, 16 * PAGE));
	/* A sub-page window, an unaligned base, an unaligned length. */
	ATF_CHECK(!pcie_window_fits_pages(0x40000000UL, PAGE / 2));
	ATF_CHECK(!pcie_window_fits_pages(0x40000800UL, PAGE));
	ATF_CHECK(!pcie_window_fits_pages(0x40000000UL, PAGE + 0x10));
	ATF_CHECK(!pcie_window_fits_pages(0x40000000UL, 0));
	/* A window that wraps the address space has no pages of its own. */
	ATF_CHECK(!pcie_window_fits_pages(UINT64_C(0xfffffffffffff000),
	    2 * PAGE));
	/* The last page of the address space is a page like any other. */
	ATF_CHECK(pcie_window_fits_pages(UINT64_C(0xfffffffffffff000), PAGE));
}

/*
 * The read view of a window that does not fill its pages: allowed if the
 * window is prefetchable (a read of its neighbour in the page has no side
 * effect to fear), denied otherwise.
 */
ATF_TC_WITHOUT_HEAD(subpage_read_view_needs_a_prefetchable_window);
ATF_TC_BODY(subpage_read_view_needs_a_prefetchable_window, tc)
{

	ATF_CHECK(pcie_window_read_view_allowed(0x40000000UL, PAGE, false));
	ATF_CHECK(pcie_window_read_view_allowed(0x40000000UL, PAGE, true));
	ATF_CHECK(pcie_window_read_view_allowed(0x40000000UL, PAGE / 2, true));
	ATF_CHECK(!pcie_window_read_view_allowed(0x40000000UL, PAGE / 2,
	    false));
	ATF_CHECK(!pcie_window_read_view_allowed(0x40000800UL, PAGE, false));
	ATF_CHECK(pcie_window_read_view_allowed(0x40000800UL, PAGE, true));
}

/* Prefetchable is a promise about a window, never about a range that is none. */
ATF_TC_WITHOUT_HEAD(read_view_needs_a_valid_range);
ATF_TC_BODY(read_view_needs_a_valid_range, tc)
{
	int prefetchable;

	for (prefetchable = 0; prefetchable < 2; prefetchable++) {
		ATF_CHECK(!pcie_window_read_view_allowed(0x40000000UL, 0,
		    prefetchable != 0));
		ATF_CHECK(!pcie_window_read_view_allowed(
		    UINT64_C(0xfffffffffffff000), 2 * PAGE, prefetchable != 0));
		ATF_CHECK(!pcie_window_read_view_allowed(UINT64_MAX, 2,
		    prefetchable != 0));
	}
}

/*
 * A BAR that shares its page with a neighbour it does not know gets no read
 * view, whatever the permission of the mapping: its page attribute is that of
 * a register window, Device, so a page that is entered read-only later is
 * Device too, and a read of the neighbour's register is never speculated.
 */
ATF_TC_WITHOUT_HEAD(bar_read_view_does_not_follow_the_permission);
ATF_TC_BODY(bar_read_view_does_not_follow_the_permission, tc)
{
	int asked, page;

	/* The permission is not part of the answer, either way. */
	ATF_CHECK(!pcie_bar_read_view_ok(true, 0x40000000UL, 0x100, false));
	ATF_CHECK(!pcie_bar_read_view_ok(false, 0x40000000UL, 0x100, false));
	ATF_CHECK(pcie_bar_read_view_ok(true, 0x40000000UL, 0x100, true));
	ATF_CHECK(pcie_bar_read_view_ok(false, 0x40000000UL, 0x100, true));
	ATF_CHECK(pcie_bar_read_view_ok(true, 0x40000000UL, PAGE, false));
	/* The writable mapping of the shared page: Device for both permissions. */
	asked = pcie_asked_for_view(&attrs, attrs.write_combining, false);
	page = pcie_memattr_policy(&attrs, asked, PCIE_ACCESS_READ_WRITE,
	    false, true);
	ATF_CHECK_EQ(page, attrs.device);
	ATF_CHECK_EQ(enter(page, true).attr, attrs.device);
	ATF_CHECK_EQ(enter(page, false).attr, attrs.device);
	check_allowed(enter(page, false));
	/* The prefetchable one has the read view for a mapping that cannot write. */
	asked = pcie_asked_for_view(&attrs, attrs.write_combining, true);
	page = pcie_memattr_policy(&attrs, asked, PCIE_ACCESS_READ_WRITE,
	    false, true);
	ATF_CHECK_EQ(page, attrs.device_bulk);
	ATF_CHECK_EQ(enter(page, false).attr, attrs.window_read);
}

/*
 * A BAR that does not fill its pages and is not prefetchable gets no read
 * view: its page attribute is that of a register window, which is Device
 * for either permission, so the entry of a mapping that cannot write is
 * Device too.
 */
ATF_TC_WITHOUT_HEAD(subpage_bar_gets_no_read_view);
ATF_TC_BODY(subpage_bar_gets_no_read_view, tc)
{
	int asked, page;
	struct entry e;

	/* A 256-byte BAR at the start of a page, not prefetchable. */
	ATF_CHECK(!pcie_window_read_view_allowed(0x40000000UL, 0x100, false));
	asked = pcie_asked_for_view(&attrs, attrs.write_combining, false);
	page = pcie_memattr_policy(&attrs, asked, PCIE_ACCESS_READ_WRITE,
	    false, true);
	e = enter(page, false);
	ATF_CHECK_EQ(e.attr, attrs.device);
	check_allowed(e);
	/* A prefetchable one, or one that fills its pages, has it. */
	ATF_CHECK(pcie_window_read_view_allowed(0x40000000UL, 0x100, true));
	asked = pcie_asked_for_view(&attrs, attrs.write_combining, true);
	page = pcie_memattr_policy(&attrs, asked, PCIE_ACCESS_READ_WRITE,
	    false, true);
	ATF_CHECK_EQ(enter(page, false).attr, attrs.window_read);
	ATF_CHECK_EQ(enter(page, true).attr, attrs.device_bulk);
	/* What was not asked as write-combining is not changed by the view. */
	ATF_CHECK_EQ(pcie_asked_for_view(&attrs, attrs.uncacheable, false),
	    attrs.uncacheable);
	ATF_CHECK_EQ(pcie_asked_for_view(&attrs, attrs.write_back, false),
	    attrs.write_back);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, pte_memattr_is_identity_but_for_bulk);
	ATF_TP_ADD_TC(tp, pcie_pte_memattr_never_pairs_read_with_write);
	ATF_TP_ADD_TC(tp, access_follows_the_permission);
	ATF_TP_ADD_TC(tp, window_fits_pages);
	ATF_TP_ADD_TC(tp, subpage_read_view_needs_a_prefetchable_window);
	ATF_TP_ADD_TC(tp, read_view_needs_a_valid_range);
	ATF_TP_ADD_TC(tp, bar_read_view_does_not_follow_the_permission);
	ATF_TP_ADD_TC(tp, subpage_bar_gets_no_read_view);
	return (atf_no_error());
}
