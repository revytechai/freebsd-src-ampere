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

/* What pmap_enter() does: the attribute follows the permission asked. */
static __inline struct entry
enter(int page_attr, bool prot_write)
{
	struct entry e = {
		.attr = pcie_pte_memattr(&attrs, page_attr,
		    pcie_access_of(prot_write)),
		.writable = prot_write,
	};

	return (e);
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
