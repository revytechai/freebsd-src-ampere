/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The change of the attribute of a range of the kernel's, one run of pages at
 * a time: pure, so that it can be tested from userland.  A range that a
 * driver changes can be partly RAM and partly a window, and the rule of
 * pcie_device_mappings(4) gives each page its own attribute; the pages that
 * get the same one are changed together, and the pages are looked at in order
 * of their addresses.
 */

#ifndef	_DEV_PCI_PCIE_CHANGE_ATTR_H_
#define	_DEV_PCI_PCIE_CHANGE_ATTR_H_

#include <sys/param.h>
#include <sys/types.h>

/* What a change of a range needs from the architecture and from the rule. */
struct pcie_change_ops {
	/*
	 * Take and release the lock that keeps the mappings of the range as
	 * they are, the architecture's own: the pmap lock.  The whole of a
	 * change, the look at each page and every run, is made with it held.
	 */
	void (*lock)(void);
	void (*unlock)(void);
	/*
	 * The physical address of the page at "va"; 0 where it is not mapped.
	 * Called with the lock held.
	 */
	uint64_t (*kextract)(uint64_t va);
	/* The attribute that the rule gives the page at "pa", asked "attr". */
	int (*page_attr)(uint64_t pa, int attr);
	/*
	 * Change [va, va + size), whole pages, to "attr"; 0 or an errno.
	 * Called with the lock held, and does not take it.
	 */
	int (*change)(uint64_t va, uint64_t size, int attr);
};

/* The physical address that "kextract" gives for a page that is not mapped. */
#define	PCIE_CHANGE_NOT_MAPPED	0

/*
 * The attribute for the page at "va": the rule's, except for a page that is
 * not mapped, which keeps the one that was asked so that the architecture's
 * change refuses it as it always did.
 */
static __inline int
pcie_change_page_attr(const struct pcie_change_ops *ops, uint64_t va, int attr)
{
	uint64_t pa = ops->kextract(va);

	return (pa == PCIE_CHANGE_NOT_MAPPED ? attr : ops->page_attr(pa, attr));
}

/*
 * Change [va, va + size) to "attr" as the rule says: each maximal run of
 * pages that get one attribute is changed with one call.  A range with no
 * pages in it, or one that wraps the address space, is given to "change" as
 * it is, so that the architecture's own answer for it stands.  So is a range
 * with a page that is not mapped in it, which is looked for before anything is
 * changed: the architecture refuses the whole range, as it always did, and not
 * the runs that come after the page.  A change that then fails part-way, for a
 * reason that only the architecture knows, ends the walk with its error.
 */
static __inline int
pcie_change_runs(const struct pcie_change_ops *ops, uint64_t va,
    uint64_t size, int attr)
{
	uint64_t base, end, run_start;
	int run_attr, page_attr, error;

	base = va & ~(uint64_t)PAGE_MASK;
	end = (va + size + PAGE_MASK) & ~(uint64_t)PAGE_MASK;
	if (size == 0 || va + size < va || end < base)
		return (ops->change(va, size, attr));
	for (va = base; va < end; va += PAGE_SIZE)
		if (ops->kextract(va) == PCIE_CHANGE_NOT_MAPPED)
			return (ops->change(base, end - base, attr));
	run_start = base;
	run_attr = pcie_change_page_attr(ops, base, attr);
	for (va = base + PAGE_SIZE; va < end; va += PAGE_SIZE) {
		page_attr = pcie_change_page_attr(ops, va, attr);
		if (page_attr == run_attr)
			continue;
		error = ops->change(run_start, va - run_start, run_attr);
		if (error != 0)
			return (error);
		run_start = va;
		run_attr = page_attr;
	}
	return (ops->change(run_start, end - run_start, run_attr));
}

/*
 * The change of a range, atomic as the stock one is: the lock is taken once,
 * the attribute of each page is decided from the physical address that the
 * range has under it, and every run is changed, before it is released, so that
 * no mapping can move between a decision and the change that follows it.
 * "by_rule" is whether the rule is in effect and asks about this attribute;
 * where it is not, the range is one change, as it always was.
 */
static __inline int
pcie_change_locked(const struct pcie_change_ops *ops, bool by_rule,
    uint64_t va, uint64_t size, int attr)
{
	int error;

	ops->lock();
	if (by_rule)
		error = pcie_change_runs(ops, va, size, attr);
	else
		error = ops->change(va, size, attr);
	ops->unlock();
	return (error);
}

#endif	/* _DEV_PCI_PCIE_CHANGE_ATTR_H_ */
