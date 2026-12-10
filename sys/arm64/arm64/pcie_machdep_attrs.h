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
 * and non-posted is Device-nGnRnE.  A header of its own so that a test can
 * hold the table to the kernel's names.  See pcie_device_mappings(4).
 */

#ifndef	_ARM64_ARM64_PCIE_MACHDEP_ATTRS_H_
#define	_ARM64_ARM64_PCIE_MACHDEP_ATTRS_H_

#include <machine/vm.h>

#include <dev/pci/pcie_device_mappings.h>

/* The attributes that the rule tells apart are as many as it has, not fewer. */
_Static_assert(__builtin_popcount((1U << VM_MEMATTR_UNCACHEABLE) |
    (1U << VM_MEMATTR_WRITE_COMBINING) | (1U << VM_MEMATTR_WRITE_BACK) |
    (1U << VM_MEMATTR_DEVICE) | (1U << VM_MEMATTR_DEVICE_BULK) |
    (1U << VM_MEMATTR_DEVICE_NP)) ==
    sizeof(struct pcie_attrs) / sizeof(int),
    "arm64 gives six distinct attributes to the rule");

static __inline void
pcie_machdep_attrs_arm64(struct pcie_attrs *a)
{

	a->uncacheable = VM_MEMATTR_UNCACHEABLE;
	a->write_combining = VM_MEMATTR_WRITE_COMBINING;
	a->write_back = VM_MEMATTR_WRITE_BACK;
	a->device = VM_MEMATTR_DEVICE;
	a->device_bulk = VM_MEMATTR_DEVICE_BULK;
	a->device_np = VM_MEMATTR_DEVICE_NP;
}

#endif	/* _ARM64_ARM64_PCIE_MACHDEP_ATTRS_H_ */
