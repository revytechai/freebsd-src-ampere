/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * arm64's names for the attributes that the rule of the Device mappings of
 * PCIe windows tells apart: six distinct ones.  Device is Device-nGnRE, bulk
 * is the same on the bus with the kernel emulating its unaligned accesses,
 * and non-posted is Device-nGnRnE.  A mapping that cannot write a window
 * reads it as Normal non-cacheable, which serves an unaligned access and may
 * fetch wider; it is one of the six, not a seventh.  A header of its own so
 * that a test can hold the table to the kernel's names.  See
 * pcie_device_mappings(4).
 */

#ifndef	_ARM64_ARM64_PCIE_MACHDEP_ATTRS_H_
#define	_ARM64_ARM64_PCIE_MACHDEP_ATTRS_H_

#include <machine/vm.h>

#include <dev/pci/pcie_device_mappings.h>

/* The distinct attributes that arm64 gives to the rule. */
#define	PCIE_ARM64_DISTINCT_ATTRS	6
/* The attribute of a mapping that cannot write a window: Normal non-cacheable. */
#define	PCIE_ARM64_WINDOW_READ		VM_MEMATTR_UNCACHEABLE

#define	PCIE_ARM64_ATTR_SET	((1U << VM_MEMATTR_UNCACHEABLE) |	\
    (1U << VM_MEMATTR_WRITE_COMBINING) | (1U << VM_MEMATTR_WRITE_BACK) |	\
    (1U << VM_MEMATTR_DEVICE) | (1U << VM_MEMATTR_DEVICE_BULK) |	\
    (1U << VM_MEMATTR_DEVICE_NP))
_Static_assert(__builtin_popcount(PCIE_ARM64_ATTR_SET) ==
    PCIE_ARM64_DISTINCT_ATTRS, "arm64 gives six distinct attributes to the rule");
_Static_assert((PCIE_ARM64_ATTR_SET & (1U << PCIE_ARM64_WINDOW_READ)) != 0,
    "the read attribute is one of the attributes that the rule tells apart");

static __inline void
pcie_machdep_attrs_arm64(struct pcie_attrs *a)
{

	a->uncacheable = VM_MEMATTR_UNCACHEABLE;
	a->write_combining = VM_MEMATTR_WRITE_COMBINING;
	a->write_back = VM_MEMATTR_WRITE_BACK;
	a->device = VM_MEMATTR_DEVICE;
	a->device_bulk = VM_MEMATTR_DEVICE_BULK;
	a->device_np = VM_MEMATTR_DEVICE_NP;
	a->window_read = PCIE_ARM64_WINDOW_READ;
}

#endif	/* _ARM64_ARM64_PCIE_MACHDEP_ATTRS_H_ */
