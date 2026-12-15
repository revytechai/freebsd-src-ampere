/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The sysctls of the Device mappings of PCIe windows, hw.pci.device_mappings:
 * read-only views of the state that pcie_device_mappings.c decides at boot.
 * They are here, and not there, because hw.pci exists only where there is a
 * PCI bus, and the mappings are decided on every machine.  See
 * pcie_device_mappings(4).
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/sysctl.h>

#include <vm/vm.h>

#include <dev/pci/pcie_device_mappings.h>
#include <dev/pci/pcie_kept_ranges.h>

SYSCTL_DECL(_hw_pci);

SYSCTL_NODE(_hw_pci, OID_AUTO, device_mappings, CTLFLAG_RD | CTLFLAG_MPSAFE,
    0, "Device mappings of PCIe windows; see " PCIE_PLATFORM_DOC);

SYSCTL_STRING(_hw_pci_device_mappings, OID_AUTO, enable, CTLFLAG_RD,
    pcie_device_mappings_enable, sizeof(pcie_device_mappings_enable),
    "Device mappings of PCIe windows; the accepted words are in "
    "enable_values");

SYSCTL_CONST_STRING(_hw_pci_device_mappings, OID_AUTO, enable_values,
    CTLFLAG_RD, PCIE_ENABLE_VALUES,
    "The words that enable accepts, as the loader tunable");

SYSCTL_BOOL(_hw_pci_device_mappings, OID_AUTO, active, CTLFLAG_RD,
    &pcie_device_mappings_state, 0,
    "Whether the Device mappings of PCIe windows are in effect");

SYSCTL_STRING(_hw_pci_device_mappings, OID_AUTO, ecam_read, CTLFLAG_RD,
    pcie_ecam_knob_shown, sizeof(pcie_ecam_knob_shown),
    "How the host bridges read configuration: as the platforms say, or the "
    "aligned dword everywhere; the accepted words are in ecam_read_values");

SYSCTL_CONST_STRING(_hw_pci_device_mappings, OID_AUTO, ecam_read_values,
    CTLFLAG_RD, PCIE_ECAM_KNOB_VALUES,
    "The words that ecam_read accepts, as the loader tunable");

SYSCTL_UINT(_hw_pci_device_mappings, OID_AUTO, kept_ranges, CTLFLAG_RD,
    &pcie_kept_count_shown, 0,
    "Ranges that drivers keep as they asked for them");

static int
sysctl_kept_ranges_max(SYSCTL_HANDLER_ARGS)
{
	u_int max = PCIE_KEPT_RANGES_MAX;

	return (sysctl_handle_int(oidp, &max, 0, req));
}
SYSCTL_PROC(_hw_pci_device_mappings, OID_AUTO, kept_ranges_max,
    CTLTYPE_UINT | CTLFLAG_RD | CTLFLAG_MPSAFE, NULL, 0,
    sysctl_kept_ranges_max, "IU", "The most ranges that drivers can keep");
