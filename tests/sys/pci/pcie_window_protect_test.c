/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the change of the permission of a kernel mapping of a window with
 * its attribute (pcie_window_protect.h): the pure part of
 * pcie_window_protect(), with a fake kernel map and a fake RAM.
 */

#include <sys/param.h>

#include <errno.h>
#include <stdint.h>

#include <atf-c.h>

#include <dev/pci/pcie_device_mappings.h>
#include <dev/pci/pcie_window_protect.h>

#include "pcie_policy_common.h"

/* The kernel map of the tests: virtual pages from VA_BASE, one to one. */
#define	VA_BASE		0xffff000000000000UL
#define	PA_BASE		0x100000000UL
#define	NPAGES		8
#define	RAM_PAGE	3	/* the page of the range that is RAM */
#define	UNMAPPED_PAGE	5	/* the page of the range that is not mapped */
#define	WINDOW_B_PAGE	4	/* the first page of a second window */
#define	PA_BASE_B	(PA_BASE + (WINDOW_B_PAGE + 1) * PAGE_SIZE)
				/* one page after the first window's */

/* What the fakes saw, and what they were told to do. */
static bool ram_in_the_middle;
static bool unmapped_in_the_middle;
static bool two_windows;
static bool adjacent_windows;
static u_int changes;
static uint64_t changed_va, changed_size;
static enum pcie_mapping_access changed_access;
static int changed_attr;
static int change_error;

static uint64_t
fake_kextract(uint64_t va)
{
	uint64_t page = (va - VA_BASE) / PAGE_SIZE;

	if (unmapped_in_the_middle && page == UNMAPPED_PAGE)
		return (PCIE_PROTECT_NOT_MAPPED);
	if (two_windows && page >= WINDOW_B_PAGE)
		return (adjacent_windows ? PA_BASE + page * PAGE_SIZE :
		    PA_BASE_B + (page - WINDOW_B_PAGE) * PAGE_SIZE);
	return (PA_BASE + page * PAGE_SIZE);
}

static bool
fake_is_window(uint64_t pa)
{
	uint64_t page = (pa - PA_BASE) / PAGE_SIZE;

	return (!(ram_in_the_middle && page == RAM_PAGE));
}

static int
fake_change(uint64_t va, uint64_t size, enum pcie_mapping_access access,
    int attr)
{

	changes++;
	changed_va = va;
	changed_size = size;
	changed_access = access;
	changed_attr = attr;
	return (change_error);
}

static const struct pcie_protect_ops ops = {
	.kextract = fake_kextract,
	.is_window = fake_is_window,
	.change = fake_change,
};

static void
reset(void)
{

	ram_in_the_middle = unmapped_in_the_middle = false;
	two_windows = adjacent_windows = false;
	changes = 0;
	change_error = 0;
}

static int
protect(bool active, uint64_t va, uint64_t size,
    enum pcie_mapping_access access)
{

	return (pcie_protect_runs(&attrs, active, &ops, va, size, access));
}

/* A read-only change gives the read attribute, a read-write one the bulk. */
ATF_TC_WITHOUT_HEAD(window_protect_runs_follow_the_rule);
ATF_TC_BODY(window_protect_runs_follow_the_rule, tc)
{

	reset();
	ATF_CHECK_EQ(protect(true, VA_BASE, NPAGES * PAGE_SIZE,
	    PCIE_ACCESS_READ_ONLY), 0);
	ATF_CHECK_EQ(changes, 1);
	ATF_CHECK_EQ(changed_va, VA_BASE);
	ATF_CHECK_EQ(changed_size, NPAGES * PAGE_SIZE);
	ATF_CHECK_EQ(changed_access, PCIE_ACCESS_READ_ONLY);
	ATF_CHECK_EQ(changed_attr, attrs.window_read);
	ATF_CHECK_EQ(protect(true, VA_BASE, NPAGES * PAGE_SIZE,
	    PCIE_ACCESS_READ_WRITE), 0);
	ATF_CHECK_EQ(changes, 2);
	ATF_CHECK_EQ(changed_access, PCIE_ACCESS_READ_WRITE);
	ATF_CHECK_EQ(changed_attr, attrs.device_bulk);
}

/* A page of RAM in the middle refuses the whole range, changing nothing. */
ATF_TC_WITHOUT_HEAD(window_protect_refuses_ram_in_the_middle);
ATF_TC_BODY(window_protect_refuses_ram_in_the_middle, tc)
{

	reset();
	ram_in_the_middle = true;
	ATF_CHECK_EQ(protect(true, VA_BASE, NPAGES * PAGE_SIZE,
	    PCIE_ACCESS_READ_ONLY), EINVAL);
	ATF_CHECK_EQ(protect(true, VA_BASE, NPAGES * PAGE_SIZE,
	    PCIE_ACCESS_READ_WRITE), EINVAL);
	/* The pages on one side of it are windows, and are changed. */
	ATF_CHECK_EQ(protect(true, VA_BASE, RAM_PAGE * PAGE_SIZE,
	    PCIE_ACCESS_READ_ONLY), 0);
	ATF_CHECK_EQ(changes, 1);
}

ATF_TC_WITHOUT_HEAD(window_protect_refuses_an_unmapped_page);
ATF_TC_BODY(window_protect_refuses_an_unmapped_page, tc)
{

	reset();
	unmapped_in_the_middle = true;
	ATF_CHECK_EQ(protect(true, VA_BASE, NPAGES * PAGE_SIZE,
	    PCIE_ACCESS_READ_ONLY), EINVAL);
	ATF_CHECK_EQ(changes, 0);
}

ATF_TC_WITHOUT_HEAD(window_protect_refuses_an_empty_or_wrapping_range);
ATF_TC_BODY(window_protect_refuses_an_empty_or_wrapping_range, tc)
{

	reset();
	ATF_CHECK_EQ(protect(true, VA_BASE, 0, PCIE_ACCESS_READ_ONLY), EINVAL);
	ATF_CHECK_EQ(protect(true, UINT64_MAX - PAGE_SIZE + 1, 2 * PAGE_SIZE,
	    PCIE_ACCESS_READ_ONLY), EINVAL);
	ATF_CHECK_EQ(changes, 0);
}

/* A range that does not start or end on a page is refused, changing nothing. */
ATF_TC_WITHOUT_HEAD(window_protect_refuses_an_unaligned_range);
ATF_TC_BODY(window_protect_refuses_an_unaligned_range, tc)
{

	reset();
	ATF_CHECK_EQ(protect(true, VA_BASE + 0x10, PAGE_SIZE,
	    PCIE_ACCESS_READ_ONLY), EINVAL);
	ATF_CHECK_EQ(protect(true, VA_BASE, PAGE_SIZE + 0x10,
	    PCIE_ACCESS_READ_ONLY), EINVAL);
	ATF_CHECK_EQ(protect(true, VA_BASE + 0x10, PAGE_SIZE + 0x10,
	    PCIE_ACCESS_READ_WRITE), EINVAL);
	ATF_CHECK_EQ(protect(true, UINT64_MAX - PAGE_SIZE + 2, 2 * PAGE_SIZE,
	    PCIE_ACCESS_READ_ONLY), EINVAL);
	ATF_CHECK_EQ(changes, 0);
}

/*
 * The pages of a window are physically contiguous: a range whose pages are
 * not is refused, changing nothing.
 */
ATF_TC_WITHOUT_HEAD(window_protect_refuses_a_range_of_discontiguous_pages);
ATF_TC_BODY(window_protect_refuses_a_range_of_discontiguous_pages, tc)
{

	reset();
	two_windows = true;
	ATF_CHECK_EQ(protect(true, VA_BASE, NPAGES * PAGE_SIZE,
	    PCIE_ACCESS_READ_ONLY), EINVAL);
	ATF_CHECK_EQ(protect(true, VA_BASE + (WINDOW_B_PAGE - 1) * PAGE_SIZE,
	    2 * PAGE_SIZE, PCIE_ACCESS_READ_WRITE), EINVAL);
	ATF_CHECK_EQ(changes, 0);
	/* Each window on its own is contiguous, and is changed. */
	ATF_CHECK_EQ(protect(true, VA_BASE, WINDOW_B_PAGE * PAGE_SIZE,
	    PCIE_ACCESS_READ_ONLY), 0);
	ATF_CHECK_EQ(protect(true, VA_BASE + WINDOW_B_PAGE * PAGE_SIZE,
	    (NPAGES - WINDOW_B_PAGE) * PAGE_SIZE, PCIE_ACCESS_READ_ONLY), 0);
	ATF_CHECK_EQ(changes, 2);
}

/*
 * Two windows that are physically adjacent are not told apart: their pages
 * are contiguous, and the caller, who owns the mapping of the whole range,
 * has them changed together, with the same permission and attribute.
 */
ATF_TC_WITHOUT_HEAD(window_protect_changes_adjacent_windows_together);
ATF_TC_BODY(window_protect_changes_adjacent_windows_together, tc)
{

	reset();
	two_windows = adjacent_windows = true;
	ATF_CHECK_EQ(protect(true, VA_BASE, NPAGES * PAGE_SIZE,
	    PCIE_ACCESS_READ_ONLY), 0);
	ATF_CHECK_EQ(changes, 1);
	ATF_CHECK_EQ(changed_va, VA_BASE);
	ATF_CHECK_EQ(changed_size, NPAGES * PAGE_SIZE);
	ATF_CHECK_EQ(changed_access, PCIE_ACCESS_READ_ONLY);
}

/* With the mappings off, every entry keeps the attribute it already has. */
ATF_TC_WITHOUT_HEAD(window_protect_off_leaves_the_attribute);
ATF_TC_BODY(window_protect_off_leaves_the_attribute, tc)
{

	reset();
	ATF_CHECK_EQ(protect(false, VA_BASE, PAGE_SIZE,
	    PCIE_ACCESS_READ_ONLY), 0);
	ATF_CHECK_EQ(changed_attr, PCIE_ATTR_UNCHANGED);
	ATF_CHECK_EQ(protect(false, VA_BASE, PAGE_SIZE,
	    PCIE_ACCESS_READ_WRITE), 0);
	ATF_CHECK_EQ(changed_attr, PCIE_ATTR_UNCHANGED);
}

/* What the architecture's change answers is the answer. */
ATF_TC_WITHOUT_HEAD(window_protect_returns_the_changes_error);
ATF_TC_BODY(window_protect_returns_the_changes_error, tc)
{

	reset();
	change_error = ENOMEM;
	ATF_CHECK_EQ(protect(true, VA_BASE, PAGE_SIZE,
	    PCIE_ACCESS_READ_ONLY), ENOMEM);
}

/*
 * A change of the permission or of the attribute, or of both, that would
 * leave an entry that can write with the read attribute of a window is
 * refused, whichever of the two the change gives; the change that gives both,
 * as pcie_window_protect() does, is not.
 */
ATF_TC_WITHOUT_HEAD(window_protect_refuses_a_writable_read_view);
ATF_TC_BODY(window_protect_refuses_a_writable_read_view, tc)
{

	/*
	 * The read view with write: a permission added to a read view and the
	 * read attribute given to an entry that can write are the same entry,
	 * and the rule refuses it whichever of the two a change gives.
	 */
	ATF_CHECK(!pcie_entry_is_allowed(&attrs, true, attrs.window_read, true,
	    true));
	/* The two together, which is the helper's, is the bulk attribute. */
	ATF_CHECK(pcie_entry_is_allowed(&attrs, true, attrs.device_bulk, true,
	    true));
	/* A read-only entry may have the read attribute. */
	ATF_CHECK(pcie_entry_is_allowed(&attrs, true, attrs.window_read, false,
	    true));
	/* What is not a window, and a machine with the mappings off. */
	ATF_CHECK(pcie_entry_is_allowed(&attrs, true, attrs.window_read, true,
	    false));
	ATF_CHECK(pcie_entry_is_allowed(&attrs, false, attrs.window_read, true,
	    true));
}

/* Where the read attribute is the bulk one, no entry is the read view. */
ATF_TC_WITHOUT_HEAD(window_protect_collapsed_table_refuses_nothing);
ATF_TC_BODY(window_protect_collapsed_table_refuses_nothing, tc)
{
	static const struct pcie_attrs one = { .uncacheable = UC,
	    .write_combining = WC, .write_back = WB, .device = UC,
	    .device_bulk = UC, .device_np = UC, .window_read = UC };

	ATF_CHECK(pcie_entry_is_allowed(&one, true, one.window_read, true,
	    true));
}

/* An entry that can write is never the read view of a window. */
ATF_TC_WITHOUT_HEAD(entry_that_can_write_is_not_the_read_view);
ATF_TC_BODY(entry_that_can_write_is_not_the_read_view, tc)
{
	int attr;

	for (attr = 0; attr <= NP + 1; attr++) {
		ATF_CHECK(pcie_entry_is_allowed(&attrs, true, attr, false,
		    true));
		ATF_CHECK(pcie_entry_is_allowed(&attrs, true, attr, true,
		    false));
		ATF_CHECK(pcie_entry_is_allowed(&attrs, false, attr, true,
		    true));
		ATF_CHECK_EQ(pcie_entry_is_allowed(&attrs, true, attr, true,
		    true), attr != attrs.window_read);
	}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, window_protect_runs_follow_the_rule);
	ATF_TP_ADD_TC(tp, window_protect_refuses_ram_in_the_middle);
	ATF_TP_ADD_TC(tp, window_protect_refuses_an_unmapped_page);
	ATF_TP_ADD_TC(tp, window_protect_refuses_an_empty_or_wrapping_range);
	ATF_TP_ADD_TC(tp, window_protect_refuses_an_unaligned_range);
	ATF_TP_ADD_TC(tp, window_protect_refuses_a_range_of_discontiguous_pages);
	ATF_TP_ADD_TC(tp, window_protect_changes_adjacent_windows_together);
	ATF_TP_ADD_TC(tp, window_protect_off_leaves_the_attribute);
	ATF_TP_ADD_TC(tp, window_protect_returns_the_changes_error);
	ATF_TP_ADD_TC(tp, window_protect_refuses_a_writable_read_view);
	ATF_TP_ADD_TC(tp, window_protect_collapsed_table_refuses_nothing);
	ATF_TP_ADD_TC(tp, entry_that_can_write_is_not_the_read_view);
	return (atf_no_error());
}
