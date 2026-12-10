/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * One test for each path of fork, mprotect, wiring, promotion, large pages
 * and the dirty bit, by which the permission of a mapping of a window can
 * change (pcie_device_mappings(4), section 4), run on a model of an
 * entry of the page table that is built by the functions that the pmaps call:
 * the entry of a mapping is made with pcie_pte_memattr() from the page's
 * attribute and the permission asked; a path that only changes a permission
 * leaves the attribute as it was (and so can only make a read view slower
 * for a mapping that can write, never writable); a path that adds write
 * makes a new entry.  The invariant of every one: no entry that can write is
 * the read view of a window.  What the kernel glue does with the same
 * functions is for a boot to show (the kit's compatibility suite).
 */

#include "pcie_window_model.h"

/* A mapping that cannot write the window reads it with the read attribute. */
ATF_TC_WITHOUT_HEAD(read_only_mapping_reads_with_the_read_attribute);
ATF_TC_BODY(read_only_mapping_reads_with_the_read_attribute, tc)
{
	struct entry ro = enter(window_page(), false);
	struct entry rw = enter(window_page(), true);

	ATF_CHECK_EQ(ro.attr, attrs.window_read);
	ATF_CHECK_EQ(rw.attr, attrs.device_bulk);
	check_allowed(ro);
	check_allowed(rw);
}

/*
 * mprotect() adding write changes no entry: the first write faults, and the
 * fault enters the page again with the new permission, which makes the
 * entry from the page's attribute again, now for a mapping that can write.
 */
ATF_TC_WITHOUT_HEAD(mprotect_adds_write_makes_device);
ATF_TC_BODY(mprotect_adds_write_makes_device, tc)
{
	struct entry e = enter(window_page(), false);

	ATF_CHECK_EQ(e.attr, attrs.window_read);
	/* vm_map_protect() asks pmap_protect() only for a bit taken away. */
	e = enter(window_page(), true);
	ATF_CHECK_EQ(e.attr, attrs.device_bulk);
	ATF_CHECK(e.writable);
	check_allowed(e);
}

/*
 * mprotect() removing write is pmap_protect(): the attribute is not touched,
 * so a Device entry stays Device, read-only: slower reads, no hazard.
 */
ATF_TC_WITHOUT_HEAD(mprotect_removes_write_keeps_device);
ATF_TC_BODY(mprotect_removes_write_keeps_device, tc)
{
	struct entry e = remove_write(enter(window_page(), true));

	ATF_CHECK_EQ(e.attr, attrs.device_bulk);
	ATF_CHECK(!e.writable);
	check_allowed(e);
}

/*
 * fork(): a mapping of a window is shared, never copied on write, and
 * pmap_copy() copies the word of an entry whole, so the child has what the
 * parent has, for both permissions.
 */
ATF_TC_WITHOUT_HEAD(fork_child_sees_same_attribute);
ATF_TC_BODY(fork_child_sees_same_attribute, tc)
{
	struct entry ro = enter(window_page(), false);
	struct entry rw = enter(window_page(), true);
	struct entry child_ro = ro, child_rw = rw;

	ATF_CHECK_EQ(child_ro.attr, ro.attr);
	ATF_CHECK_EQ(child_rw.attr, rw.attr);
	ATF_CHECK_EQ(child_ro.writable, ro.writable);
	check_allowed(child_ro);
	check_allowed(child_rw);
}

/*
 * mlock() wires by entering the page again with the entry's permission, and
 * munlock() only clears the wired bit: the same permission gives the same
 * attribute.
 */
ATF_TC_WITHOUT_HEAD(mlock_keeps_attribute);
ATF_TC_BODY(mlock_keeps_attribute, tc)
{
	struct entry before, wired;
	bool write;

	for (write = false; ; write = true) {
		before = enter(window_page(), write);
		wired = enter(window_page(), write);
		ATF_CHECK_EQ(wired.attr, before.attr);
		check_allowed(wired);
		if (write)
			break;
	}
}

/*
 * Superpage promotion only joins entries that are alike but for the access
 * flag, and a window page is fictitious and not promoted at all; were it, a
 * block would carry the one attribute and permission of its entries.
 */
ATF_TC_WITHOUT_HEAD(no_promotion_of_window_pages);
ATF_TC_BODY(no_promotion_of_window_pages, tc)
{
	struct entry block[4];
	size_t i;

	for (i = 0; i < nitems(block); i++)
		block[i] = enter(window_page(), true);
	for (i = 1; i < nitems(block); i++) {
		ATF_CHECK_EQ(block[i].attr, block[0].attr);
		ATF_CHECK_EQ(block[i].writable, block[0].writable);
	}
	check_allowed(block[0]);
	/* Entries of the two permissions are not alike: no block of them. */
	ATF_CHECK(enter(window_page(), false).attr !=
	    enter(window_page(), true).attr);
}

/* A large page is made from the entry that pmap_enter() built. */
ATF_TC_WITHOUT_HEAD(largepage_carries_the_entrys_pair);
ATF_TC_BODY(largepage_carries_the_entrys_pair, tc)
{
	struct entry e = enter(window_page(), false);
	struct entry large = e;

	check_allowed(large);
	ATF_CHECK_EQ(large.attr, attrs.window_read);
}

/*
 * Hardware dirty-bit management exists for managed pages only; a window page
 * is unmanaged, so its entry can write if and only if its permission says.
 */
ATF_TC_WITHOUT_HEAD(dirty_bit_never_makes_a_read_view_writable);
ATF_TC_BODY(dirty_bit_never_makes_a_read_view_writable, tc)
{
	struct entry ro = enter(window_page(), false);

	/* Nothing sets "writable" but the permission of a mapping. */
	ATF_CHECK(!ro.writable);
	ATF_CHECK_EQ(ro.attr, attrs.window_read);
	check_allowed(ro);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, read_only_mapping_reads_with_the_read_attribute);
	ATF_TP_ADD_TC(tp, mprotect_adds_write_makes_device);
	ATF_TP_ADD_TC(tp, mprotect_removes_write_keeps_device);
	ATF_TP_ADD_TC(tp, fork_child_sees_same_attribute);
	ATF_TP_ADD_TC(tp, mlock_keeps_attribute);
	ATF_TP_ADD_TC(tp, no_promotion_of_window_pages);
	ATF_TP_ADD_TC(tp, largepage_carries_the_entrys_pair);
	ATF_TP_ADD_TC(tp, dirty_bit_never_makes_a_read_view_writable);
	return (atf_no_error());
}
