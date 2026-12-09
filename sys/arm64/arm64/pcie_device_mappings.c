/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The knob of the Device mappings of PCIe windows; see
 * pcie_device_mappings(4).
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/sysctl.h>

#include <machine/md_var.h>

/* The values of machdep.pcie_device_mappings.enable. */
enum pcie_device_mappings_enable {
	PCIE_DEVICE_MAPPINGS_AUTO = -1,	/* off: nothing recognises a machine */
	PCIE_DEVICE_MAPPINGS_OFF = 0,	/* never */
	PCIE_DEVICE_MAPPINGS_ON = 1	/* always */
};

SYSCTL_NODE(_machdep, OID_AUTO, pcie_device_mappings,
    CTLFLAG_RD | CTLFLAG_MPSAFE, 0,
    "Device mappings of PCIe windows; see pcie_device_mappings(4)");

static int pcie_device_mappings_enable = PCIE_DEVICE_MAPPINGS_AUTO;
SYSCTL_INT(_machdep_pcie_device_mappings, OID_AUTO, enable,
    CTLFLAG_RDTUN, &pcie_device_mappings_enable, 0,
    "Alignment fault emulation: -1 auto (the same as 0, off, until a "
    "platform is recognised), 0 off, 1 on");

static int pcie_device_mappings_state;
SYSCTL_INT(_machdep_pcie_device_mappings, OID_AUTO, active,
    CTLFLAG_RD, &pcie_device_mappings_state, 0,
    "Whether the alignment fault emulation is in effect");

int
arm64_pcie_device_mappings_active(void)
{

	return (pcie_device_mappings_state);
}

static void
pcie_device_mappings_init(void *arg __unused)
{

	/* The sysctl fetches it too, but only after this has run. */
	TUNABLE_INT_FETCH("machdep.pcie_device_mappings.enable",
	    &pcie_device_mappings_enable);
	pcie_device_mappings_state = pcie_device_mappings_enable ==
	    PCIE_DEVICE_MAPPINGS_ON;
}
SYSINIT(pcie_device_mappings, SI_SUB_TUNABLES, SI_ORDER_ANY,
    pcie_device_mappings_init, NULL);
