/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What amd64 gives the Device mappings of PCIe windows: its names for the
 * attributes (pcie_machdep_attrs.h) and the whole RAM of the machine.  The
 * architecture handles misaligned accesses and memcpy() is safe on it, so
 * there is nothing to emulate and no bulk copy.  See pcie_device_mappings(4).
 */

#include <sys/param.h>
#include <sys/systm.h>

#include <vm/vm.h>
#include <vm/pmap.h>
#include <vm/vm_param.h>
#include <vm/vm_dumpset.h>

#include <dev/pci/pcie_device_mappings.h>

#include "pcie_machdep_attrs.h"

void
pcie_machdep_attrs(struct pcie_attrs *a)
{

	pcie_machdep_attrs_amd64(a);
}

/*
 * The attribute is the same for either permission here, so only the
 * permission changes.
 */
int
pcie_machdep_change_prot_attr(void *va, vm_size_t size, vm_prot_t prot,
    int attr __unused)
{

	return (pmap_change_prot(va, size, prot));
}

/*
 * The whole RAM: dump_avail[], which hammer_time() fills in getmemsize() from
 * the whole of the physical map that the firmware gave (every page of it that
 * the kernel does not refuse), and which has the kernel's own pages that
 * phys_avail[] has not.  It is a list of start and end pairs ending in a
 * pair whose end is 0; its first start is 0, so low memory is RAM here, which
 * is the side where a mistake leaves a mapping as it was asked.  Its room is
 * PHYS_AVAIL_ENTRIES words, which is the most that getmemsize() puts in it, so
 * a map that does not fit "max" is not one that this kernel makes: it panics
 * rather than drop a range, as physmem_all() does.
 */
u_int
pcie_machdep_ram_map(uint64_t *words, u_int max)
{
	u_int n;

	for (n = 0; n + PCIE_RAM_RANGE_WORDS <= max &&
	    dump_avail[n + 1] != 0; n += PCIE_RAM_RANGE_WORDS) {
		words[n] = dump_avail[n];
		words[n + 1] = dump_avail[n + 1];
	}
	/* A map that does not fit is not dropped quietly, as arm64's is not. */
	if (dump_avail[n + 1] != 0)
		panic("%s: the RAM map has more than %u words", __func__, max);
	return (n);
}
