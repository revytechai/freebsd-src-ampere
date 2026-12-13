/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The model that the tests of the permission paths of a mapping of a window
 * share: an entry of the page table as the pmap makes it, from the
 * functions that the pmaps call.
 */

#ifndef	_TESTS_SYS_PCI_PCIE_WINDOW_MODEL_H_
#define	_TESTS_SYS_PCI_PCIE_WINDOW_MODEL_H_

#include <sys/param.h>

#include <stdint.h>

#include <atf-c.h>

#include <dev/pci/pcie_device_mappings.h>
#include <dev/pci/pcie_window_protect.h>

#include "pcie_policy_common.h"

/* The entry of a mapping of a page of a window, as the pmap makes it. */
struct entry {
	int	attr;
	bool	writable;
};

/* The answer of the pmaps' question: is the page RAM, or kept by a driver? */
static __inline bool
page_left_alone(void *arg)
{

	return (*(const bool *)arg);
}

/*
 * What pmap_enter() does: the attribute follows the permission asked, and a
 * page that "left_alone" says is RAM or kept is not changed.
 */
static __inline struct entry
enter_page(int page_attr, bool prot_write, bool left_alone)
{
	struct entry e = {
		.attr = prot_write ?
		    pcie_pte_write_memattr(&attrs, page_attr, page_left_alone,
		    &left_alone) :
		    pcie_pte_memattr(&attrs, page_attr, PCIE_ACCESS_READ_ONLY),
		.writable = prot_write,
	};

	return (e);
}

/* The same for a page of a window. */
static __inline struct entry
enter(int page_attr, bool prot_write)
{

	return (enter_page(page_attr, prot_write, false));
}

/* What pmap_protect() does when a permission is taken away: only that. */
static __inline struct entry
remove_write(struct entry e)
{

	e.writable = false;
	return (e);
}

/* The page of a window that a mapping asked as write-combining has. */
static __inline int
window_page(void)
{

	return (pcie_memattr_policy(&attrs, attrs.write_combining,
	    PCIE_ACCESS_READ_WRITE, false, true));
}

static __inline void
check_allowed(struct entry e)
{

	ATF_CHECK(pcie_entry_is_allowed(&attrs, true, e.attr, e.writable,
	    true));
}

#endif	/* _TESTS_SYS_PCI_PCIE_WINDOW_MODEL_H_ */
