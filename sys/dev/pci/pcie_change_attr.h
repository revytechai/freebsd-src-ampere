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
#include <sys/errno.h>

/* What a change of a range needs from the architecture and from the rule. */
struct pcie_change_ops {
	/*
	 * Take and release the lock that keeps the mappings of the range as
	 * they are, the architecture's own: the pmap lock.  The whole of a
	 * change, the look at each page and every run, is made with it held.
	 */
	void (*lock)(void);
	void (*unlock)(void);
	/* Freeze the policy inputs for both passes under the pmap lock. */
	void (*snapshot)(void);
	/* A valid translation may have physical address zero. */
	bool (*kextract)(uint64_t va, uint64_t *pa);
	/* The attribute that the rule gives the page at "pa", asked "attr". */
	int (*page_attr)(uint64_t pa, int attr);
	/*
	 * Prepare performs all fallible work, including splitting blocks
	 * and checking aliases, without writing attributes.  Applying a
	 * prepared run under the same pmap lock cannot require allocation.
	 */
	int (*change)(uint64_t va, uint64_t size, int attr, bool prepare);
};

/* Prepare or apply each maximal run of pages with the same attribute. */
static __inline int
pcie_change_runs(const struct pcie_change_ops *ops, uint64_t base,
    uint64_t end, int attr, bool prepare)
{
	uint64_t pa, run_start, va;
	int error, page_attr, run_attr;

	run_start = base;
	if (!ops->kextract(base, &pa))
		return (EINVAL);
	run_attr = ops->page_attr(pa, attr);
	for (va = base + PAGE_SIZE; va < end; va += PAGE_SIZE) {
		if (!ops->kextract(va, &pa))
			return (EINVAL);
		page_attr = ops->page_attr(pa, attr);
		if (page_attr == run_attr)
			continue;
		error = ops->change(run_start, va - run_start, run_attr,
		    prepare);
		if (error != 0)
			return (error);
		run_start = va;
		run_attr = page_attr;
	}
	return (ops->change(run_start, end - run_start, run_attr, prepare));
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
	uint64_t base, end;
	int error;

	ops->lock();
	base = va & ~(uint64_t)PAGE_MASK;
	end = (va + size + PAGE_MASK) & ~(uint64_t)PAGE_MASK;
	if (!by_rule || size == 0)
		error = ops->change(va, size, attr, false);
	else if (va + size < va || end <= base)
		error = EINVAL;
	else {
		ops->snapshot();
		error = pcie_change_runs(ops, base, end, attr, true);
		if (error == 0)
			error = pcie_change_runs(ops, base, end, attr, false);
	}
	ops->unlock();
	return (error);
}

#endif	/* _DEV_PCI_PCIE_CHANGE_ATTR_H_ */
