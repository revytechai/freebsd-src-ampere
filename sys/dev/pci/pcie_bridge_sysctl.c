/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The properties of one PCIe host bridge as sysctls of its device, the same
 * for every ACPI host bridge driver: how its windows are mapped and how its
 * configuration reads are made, each with the words that it can show.  See
 * pcie_device_mappings(4).
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/sysctl.h>

#include <vm/vm.h>

#include <dev/pci/pcie_bridge_windows.h>
#include <dev/pci/pcie_device_mappings.h>

void
pcie_bridge_sysctls(struct _device *dev, const struct pcie_bridge_id *id,
    const struct pcie_bridge_resolved *r, enum pcie_ecam_mode ecam_read,
    const struct pcie_bridge_windows *w)
{
	enum pcie_windows windows;

	/*
	 * The windows are mapped by one rule for the machine, which a claim or
	 * the knob turns on, except those of a bridge that keeps them as asked:
	 * the bridge shows what is in effect, and the line below what its
	 * claimants declare.
	 */
	windows = pcie_device_mappings_active() != 0 && !w->kept ?
	    PCIE_WINDOWS_DEVICE : PCIE_WINDOWS_AS_ASKED;
	/* Each bridge shows its own values, in words. */
	SYSCTL_ADD_CONST_STRING(device_get_sysctl_ctx(dev),
	    SYSCTL_CHILDREN(device_get_sysctl_tree(dev)), OID_AUTO, "windows",
	    CTLFLAG_RD, pcie_windows_word(windows),
	    "How the memory windows of this host bridge are mapped: as asked "
	    "where the mappings are off or the bridge keeps its windows, and as "
	    "Device mappings by the rule of the machine otherwise; the words "
	    "are in windows_values");
	SYSCTL_ADD_CONST_STRING(device_get_sysctl_ctx(dev),
	    SYSCTL_CHILDREN(device_get_sysctl_tree(dev)), OID_AUTO,
	    "windows_values", CTLFLAG_RD, PCIE_WINDOWS_VALUES,
	    "The words that windows can show");
	SYSCTL_ADD_CONST_STRING(device_get_sysctl_ctx(dev),
	    SYSCTL_CHILDREN(device_get_sysctl_tree(dev)), OID_AUTO, "ecam_read",
	    CTLFLAG_RD, pcie_ecam_mode_word(ecam_read),
	    "How this host bridge reads a configuration register; the words "
	    "are in ecam_read_values");
	SYSCTL_ADD_CONST_STRING(device_get_sysctl_ctx(dev),
	    SYSCTL_CHILDREN(device_get_sysctl_tree(dev)), OID_AUTO,
	    "ecam_read_values", CTLFLAG_RD, PCIE_ECAM_MODE_VALUES,
	    "The words that ecam_read can show");
	if (bootverbose && r->nclaims != 0)
		device_printf(dev, "segment %u, buses %u-%u: %u platform(s) "
		    "claim this host bridge (%s): configuration reads are %s "
		    "(the platforms ask for %s); windows are mapped as %s on "
		    "this machine, and the platforms ask for %s for this "
		    "bridge; see "
		    PCIE_PLATFORM_DOC "\n", id->segment, id->bus_start,
		    id->bus_end, r->nclaims, r->first_claim,
		    pcie_ecam_mode_word(ecam_read),
		    pcie_ecam_mode_word(r->props.ecam_read),
		    pcie_windows_word(windows),
		    pcie_windows_word(r->props.windows));
}
