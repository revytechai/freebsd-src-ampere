/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What arm64 gives the Device mappings of PCIe windows: its names for the
 * attributes (pcie_machdep_attrs.h) and the whole RAM of the machine.  See
 * pcie_device_mappings(4).
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/physmem.h>

#include <vm/vm.h>
#include <vm/pmap.h>

#include <dev/pci/pcie_device_mappings.h>

#include "pcie_machdep_attrs.h"

void
pcie_machdep_attrs(struct pcie_attrs *a)
{

	pcie_machdep_attrs_arm64(a);
}

/*
 * The permission and the attribute of a kernel mapping of a window, changed
 * together under the pmap's lock.
 */
int
pcie_machdep_change_prot_attr(void *va, vm_size_t size, vm_prot_t prot,
    int attr)
{

	return (pmap_change_prot_attr(va, size, prot, attr));
}

/*
 * The whole RAM, as physmem_all() gives it, the kernel's own pages and the
 * carve-outs that a dump leaves out among them: not phys_avail[], which has
 * no kernel pages, and not dump_avail[], which has no NODUMP ranges.  It
 * refuses a map that does not fit "max" with its own panic, so no range is
 * dropped quietly.
 */
u_int
pcie_machdep_ram_map(uint64_t *words, u_int max)
{

	return (physmem_all((vm_paddr_t *)words, max));
}
