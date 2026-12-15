/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The permission paths of a mapping of a window that the kernel itself takes
 * (pcie_device_mappings(4), section 4), on the model of pcie_window_model.h:
 * the prefault entries, a mapped address entered again, a write from the
 * kernel into a read-only mapping, the kernel's own change of a mapping, and
 * the invariant over every attribute of a page.
 */

#include "pcie_window_model.h"

/* The prefault paths make read-only entries from the same function. */
ATF_TC_WITHOUT_HEAD(prefault_makes_read_only_entries);
ATF_TC_BODY(prefault_makes_read_only_entries, tc)
{
	struct entry e = enter(window_page(), false);

	ATF_CHECK(!e.writable);
	check_allowed(e);
}

/*
 * An address that is mapped already, entered again with the other
 * permission: the entry is made again from the page, with the new pair, and
 * the change of the attribute is a change of memory type, which the pmap
 * makes by break-before-make.
 */
ATF_TC_WITHOUT_HEAD(enter_over_a_mapped_address_recomputes_the_pair);
ATF_TC_BODY(enter_over_a_mapped_address_recomputes_the_pair, tc)
{
	struct entry old = enter(window_page(), false);
	struct entry new = enter(window_page(), true);

	ATF_CHECK(old.attr != new.attr);
	check_allowed(new);
	/* And back: a mapping that can no more write may read fast again. */
	old = enter(window_page(), false);
	ATF_CHECK_EQ(old.attr, attrs.window_read);
	check_allowed(old);
}

/*
 * ptrace() and copyout() into a read-only mapping are writes that fault:
 * the entry cannot write, whatever its attribute.
 */
ATF_TC_WITHOUT_HEAD(readonly_window_refuses_write_from_kernel);
ATF_TC_BODY(readonly_window_refuses_write_from_kernel, tc)
{
	struct entry e = enter(window_page(), false);

	ATF_CHECK(!e.writable);
}

/*
 * The kernel's own change of a mapping of the kernel's: the one that gives
 * both permission and attribute is the helper's; a change that would leave
 * the read view writable, by permission or by attribute, is refused.
 */
ATF_TC_WITHOUT_HEAD(kernel_change_cannot_make_the_read_view_writable);
ATF_TC_BODY(kernel_change_cannot_make_the_read_view_writable, tc)
{
	struct entry e = enter(window_page(), false);

	/* Permission added to the entry as it is. */
	ATF_CHECK(!pcie_entry_is_allowed(&attrs, true, e.attr, true, true));
	/* The read attribute given to an entry that can write. */
	ATF_CHECK(!pcie_entry_is_allowed(&attrs, true, attrs.window_read, true,
	    true));
	/* Both, as the helper gives them, is fine. */
	ATF_CHECK(pcie_entry_is_allowed(&attrs, true, attrs.device_bulk, true,
	    true));
}

/*
 * pmap_change_attr() on a read view: the rule gives a window asked as
 * write-combining the bulk attribute, and the permission stays, so the entry
 * is read-only with the Device attribute: the safe direction.
 */
ATF_TC_WITHOUT_HEAD(change_attr_on_read_view_stays_read_only);
ATF_TC_BODY(change_attr_on_read_view_stays_read_only, tc)
{
	struct entry e = enter(window_page(), false);

	e.attr = pcie_memattr_policy(&attrs, attrs.write_combining,
	    PCIE_ACCESS_READ_WRITE, false, false);
	ATF_CHECK_EQ(e.attr, attrs.device_bulk);
	ATF_CHECK(!e.writable);
	check_allowed(e);
}

/* The invariant over every page attribute and both permissions. */
ATF_TC_WITHOUT_HEAD(no_entry_that_can_write_has_the_read_attribute);
ATF_TC_BODY(no_entry_that_can_write_has_the_read_attribute, tc)
{
	int page;
	struct entry e;

	for (page = 0; page <= NP + 1; page++) {
		e = enter(page, false);
		check_allowed(e);
		e = enter(page, true);
		/* A page that has the read attribute itself is Device. */
		ATF_CHECK_EQ(e.attr, page != attrs.window_read ? page :
		    attrs.device);
		check_allowed(e);
	}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, prefault_makes_read_only_entries);
	ATF_TP_ADD_TC(tp, enter_over_a_mapped_address_recomputes_the_pair);
	ATF_TP_ADD_TC(tp, readonly_window_refuses_write_from_kernel);
	ATF_TP_ADD_TC(tp, kernel_change_cannot_make_the_read_view_writable);
	ATF_TP_ADD_TC(tp, change_attr_on_read_view_stays_read_only);
	ATF_TP_ADD_TC(tp, no_entry_that_can_write_has_the_read_attribute);
	return (atf_no_error());
}
