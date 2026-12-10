/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The change of the permission of a kernel mapping of a window, with the
 * attribute that goes with it, in one pass: pure, so that it can be tested
 * from userland.  A mapping that cannot write a window has the architecture's
 * read attribute and one that can has the bulk Device attribute; neither
 * permission is ever changed without its attribute, so no entry is writable
 * with the read attribute, not even for the length of the change.  See
 * pcie_device_mappings(4).
 */

#ifndef	_DEV_PCI_PCIE_WINDOW_PROTECT_H_
#define	_DEV_PCI_PCIE_WINDOW_PROTECT_H_

#include <sys/param.h>
#include <sys/errno.h>
#include <sys/types.h>

#include <dev/pci/pcie_attr_rule.h>

/* What a change of a range needs from the architecture and from the rule. */
struct pcie_protect_ops {
	/* The physical address of the page at "va"; 0 where it is not mapped. */
	uint64_t (*kextract)(uint64_t va);
	/* Is the page at "pa" a window: not RAM, and not kept by a driver? */
	bool (*is_window)(uint64_t pa);
	/* Change [va, va + size) to "access" and "attr", in one pass. */
	int (*change)(uint64_t va, uint64_t size,
	    enum pcie_mapping_access access, int attr);
};

/* The physical address that "kextract" gives for a page that is not mapped. */
#define	PCIE_PROTECT_NOT_MAPPED	0

/* The attribute of a change that leaves the memory type of the entry alone. */
#define	PCIE_ATTR_UNCHANGED	(-1)

/*
 * Give the mapping of [va, va + size) the permission of "access" and the
 * attribute that the rule gives a window asked as write-combining for it.
 * Every page of the range must be mapped and be a window: one that is not, a
 * page of RAM or one that a driver keeps among them, refuses the whole range
 * with EINVAL before anything is changed, as does an empty range or one that
 * wraps.  The mapping must be one that was asked as write-combining, which is
 * what the attribute below is the attribute of; a register mapping is not.
 * With the mappings off ("active" false) the attribute of every entry stays
 * as it is, and only the permission changes.  The attribute is the same for
 * every page of a range of windows, so the change is one call, and what
 * "change" answers is the answer.
 */
static __inline int
pcie_protect_runs(const struct pcie_attrs *a, bool active,
    const struct pcie_protect_ops *ops, uint64_t va, uint64_t size,
    enum pcie_mapping_access access)
{
	uint64_t base, end, pa;

	base = va & ~(uint64_t)PAGE_MASK;
	end = (va + size + PAGE_MASK) & ~(uint64_t)PAGE_MASK;
	if (size == 0 || va + size < va || end < base)
		return (EINVAL);
	for (va = base; va < end; va += PAGE_SIZE) {
		pa = ops->kextract(va);
		if (pa == PCIE_PROTECT_NOT_MAPPED || !ops->is_window(pa))
			return (EINVAL);
	}
	return (ops->change(base, end - base, access, active ?
	    pcie_memattr_policy(a, a->write_combining, access, false,
	    false) : PCIE_ATTR_UNCHANGED));
}

/*
 * Is an entry of the attribute "attr" that "writable" says can write one that
 * the rule allows, for a page that "window" says is one of a window?  The
 * invariant of the pmaps, asserted at every entry that they make.
 */
static __inline bool
pcie_entry_is_allowed(const struct pcie_attrs *a, bool active, int attr,
    bool writable, bool window)
{

	return (!(active && window && writable && attr == a->window_read &&
	    a->window_read != a->device_bulk));
}

#endif	/* _DEV_PCI_PCIE_WINDOW_PROTECT_H_ */
