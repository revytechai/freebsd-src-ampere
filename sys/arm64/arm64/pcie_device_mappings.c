/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The Device mappings of PCIe windows and their knob; see ampere_altra(4). */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/physmem.h>
#include <sys/sysctl.h>

#include <vm/vm.h>
#include <vm/vm_param.h>

#include <machine/md_var.h>

#include <arm64/ampere/ampere_altra.h>

#include "pcie_device_mappings.h"

SYSCTL_NODE(_machdep, OID_AUTO, pcie_device_mappings,
    CTLFLAG_RD | CTLFLAG_MPSAFE, 0,
    "Device mappings of PCIe windows; see ampere_altra(4)");

static int pcie_device_mappings_enable = ARM64_PCIE_ENABLE_AUTO;
SYSCTL_INT(_machdep_pcie_device_mappings, OID_AUTO, enable, CTLFLAG_RDTUN,
    &pcie_device_mappings_enable, 0,
    "Device mappings of PCIe windows: -1 auto, 0 off, 1 on");

static int pcie_device_mappings_state;
SYSCTL_INT(_machdep_pcie_device_mappings, OID_AUTO, active, CTLFLAG_RD,
    &pcie_device_mappings_state, 0,
    "Whether the Device mappings of PCIe windows are in effect");

/* The RAM map, start/end pairs, taken before any driver can map a BAR. */
static vm_paddr_t pcie_device_mappings_ram[PHYS_AVAIL_ENTRIES];
static u_int pcie_device_mappings_nram;

int
arm64_pcie_device_mappings_active(void)
{

	return (pcie_device_mappings_state);
}

vm_memattr_t
arm64_pcie_memattr(vm_paddr_t pa, vm_size_t size, vm_memattr_t attr,
    enum arm64_pcie_map_scope scope)
{

	if (!pcie_device_mappings_state)
		return (attr);
	return (arm64_pcie_memattr_policy(scope, attr,
	    arm64_pcie_in_ram(pa, size, pcie_device_mappings_ram,
	    pcie_device_mappings_nram), VM_MEMATTR_UNCACHEABLE,
	    VM_MEMATTR_WRITE_COMBINING, VM_MEMATTR_DEVICE));
}

static void
pcie_device_mappings_init(void *arg __unused)
{
	struct arm64_pcie_resolved r;
	bool detected;

	/* The sysctl fetches it too, but only after this has run. */
	TUNABLE_INT_FETCH("machdep.pcie_device_mappings.enable",
	    &pcie_device_mappings_enable);
	detected = ampere_altra_detect();
	r = arm64_pcie_device_mappings_resolve(detected,
	    pcie_device_mappings_enable);
	pcie_device_mappings_state = r.active;
	if (r.refused)
		printf("machdep.pcie_device_mappings.enable=0 is refused: "
		    "the Ampere Altra needs Device mappings; see "
		    "ampere_altra(4) section 6\n");
	if (r.active && detected)
		printf("Ampere Altra: PCIe device mappings are Device-nGnRE, "
		    "kernel alignment faults are emulated\n");
}
SYSINIT(pcie_device_mappings, SI_SUB_TUNABLES, SI_ORDER_ANY,
    pcie_device_mappings_init, NULL);

static void
pcie_device_mappings_ram_init(void *arg __unused)
{

	pcie_device_mappings_nram = physmem_all(pcie_device_mappings_ram,
	    nitems(pcie_device_mappings_ram));
}
SYSINIT(pcie_device_mappings_ram, SI_SUB_VM_CONF, SI_ORDER_ANY,
    pcie_device_mappings_ram_init, NULL);
