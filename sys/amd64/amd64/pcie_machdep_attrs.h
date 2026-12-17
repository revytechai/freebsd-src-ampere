/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * amd64's names for the attributes that the rule of the Device mappings of
 * PCIe windows tells apart: three distinct ones.  On x86 PAT uncacheable is
 * the one attribute that neither gathers nor speculates, so it is Device,
 * bulk and non-posted all at once; nothing is emulated and there is no second
 * index for the bulk case.  A header of its own so that a test can hold the
 * table to the kernel's names.  See pcie_device_mappings(4).
 */

#ifndef	_AMD64_AMD64_PCIE_MACHDEP_ATTRS_H_
#define	_AMD64_AMD64_PCIE_MACHDEP_ATTRS_H_

#include <machine/vm.h>

#include <dev/pci/pcie_device_mappings.h>

/* The distinct attributes that amd64 has for the rule: uncacheable stands for three. */
#define	PCIE_AMD64_DISTINCT_ATTRS	3
_Static_assert(__builtin_popcount((1U << VM_MEMATTR_UNCACHEABLE) |
    (1U << VM_MEMATTR_WRITE_COMBINING) | (1U << VM_MEMATTR_WRITE_BACK)) ==
    PCIE_AMD64_DISTINCT_ATTRS,
    "amd64 has uncacheable, write-combining and write-back, and no more");

static __inline void
pcie_machdep_attrs_amd64(struct pcie_attrs *a)
{

	a->uncacheable = VM_MEMATTR_UNCACHEABLE;
	a->write_combining = VM_MEMATTR_WRITE_COMBINING;
	a->write_back = VM_MEMATTR_WRITE_BACK;
	a->device = VM_MEMATTR_UNCACHEABLE;
	a->device_bulk = VM_MEMATTR_UNCACHEABLE;
	a->device_np = VM_MEMATTR_UNCACHEABLE;
	/* Nothing to win by reading: PAT uncacheable is the one safe answer. */
	a->window_read = VM_MEMATTR_UNCACHEABLE;
}

#endif	/* _AMD64_AMD64_PCIE_MACHDEP_ATTRS_H_ */
