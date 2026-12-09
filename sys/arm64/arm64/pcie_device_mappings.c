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

#include "pcie_device_mappings.h"

SYSCTL_NODE(_machdep, OID_AUTO, pcie_device_mappings,
    CTLFLAG_RD | CTLFLAG_MPSAFE, 0,
    "Device mappings of PCIe windows; see " ARM64_PCIE_MAPPINGS_DOC);

static int pcie_device_mappings_enable = ARM64_PCIE_ENABLE_AUTO;
SYSCTL_INT(_machdep_pcie_device_mappings, OID_AUTO, enable, CTLFLAG_RD,
    &pcie_device_mappings_enable, 0,
    "Device mappings of PCIe windows; the accepted values are in "
    "enable_values");

SYSCTL_STRING(_machdep_pcie_device_mappings, OID_AUTO, enable_values,
    CTLFLAG_RD, ARM64_PCIE_ENABLE_VALUES, 0,
    "The values that enable accepts, set as the number: a value, then its "
    "word");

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
	const struct arm64_pcie_platform *platform;
	struct arm64_pcie_resolved r;
	const char *cannot_tell;

	/* Only this fetches it: the sysctl is read only, so no later fetch. */
	TUNABLE_INT_FETCH(ARM64_PCIE_ENABLE_TUNABLE,
	    &pcie_device_mappings_enable);
	platform = arm64_pcie_platform_detect(&cannot_tell);
	if (cannot_tell != NULL)
		printf(ARM64_PCIE_UNKNOWN_FMT, cannot_tell);
	r = arm64_pcie_device_mappings_resolve(platform != NULL,
	    pcie_device_mappings_enable);
	pcie_device_mappings_state = r.active;
	if (r.unknown)
		printf("machdep.pcie_device_mappings.enable=%d is not one of "
		    "%s: it is taken for auto; set the number in "
		    "/boot/loader.conf\n", pcie_device_mappings_enable,
		    ARM64_PCIE_ENABLE_VALUES);
	/* The knob reads the value in effect, not the one that was set. */
	pcie_device_mappings_enable = r.enable;
	if (r.refused)
		printf("machdep.pcie_device_mappings.enable=0 is refused: "
		    "the %s needs Device mappings; see %s\n", platform->name,
		    ARM64_PCIE_MAPPINGS_DOC);
	if (r.active && platform == NULL)
		printf("Device mappings of PCIe windows: forced on by "
		    ARM64_PCIE_ENABLE_TUNABLE "\n");
	if (r.active && platform != NULL)
		printf("%s: PCIe device mappings are Device-nGnRE, "
		    "kernel alignment faults are emulated\n", platform->name);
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
