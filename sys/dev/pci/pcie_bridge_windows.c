/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The per-bridge opt-out of the Device mappings of PCIe windows for the ACPI
 * host bridge drivers: the memory windows that the firmware gives a bridge
 * (its _CRS, read when the bridge attaches) are kept as the drivers ask for
 * them.  The same for every ACPI host bridge driver.  See
 * pcie_device_mappings(4).
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>

#include <vm/vm.h>

#include <contrib/dev/acpica/include/acpi.h>

#include <dev/pci/pcie_bridge_windows.h>
#include <dev/pci/pcie_device_mappings.h>

/* What the walk of the _CRS of one bridge gathers. */
struct pcie_crs_walk {
	struct pcie_bridge_windows	*windows;
	bool				refused;	/* a window could not be kept */
	enum pcie_bridge_window_result	why;		/* the first that was not */
};

/* The windows that a bridge produces are the memory ranges among its address spaces. */
static ACPI_STATUS
pcie_bridge_windows_crs(ACPI_RESOURCE *res, void *context)
{
	struct pcie_crs_walk *walk = context;
	ACPI_RESOURCE_ADDRESS64 address;
	enum pcie_bridge_window_result result;

	/* Any kind of address space descriptor, as the 64-bit one. */
	if (ACPI_FAILURE(AcpiResourceToAddress64(res, &address)))
		return (AE_OK);
	if (address.ProducerConsumer != ACPI_PRODUCER ||
	    address.ResourceType != ACPI_MEMORY_RANGE)
		return (AE_OK);
	result = pcie_bridge_windows_add(walk->windows, address.Address.Minimum,
	    address.Address.AddressLength, address.Address.TranslationOffset);
	if (result != PCIE_BRIDGE_WINDOW_ADDED &&
	    result != PCIE_BRIDGE_WINDOW_EMPTY && !walk->refused) {
		walk->refused = true;
		walk->why = result;
	}
	return (AE_OK);
}

static int
pcie_bridge_keep_range(uint64_t pa, uint64_t size)
{

	return (pcie_keep_range(pa, size));
}

static int
pcie_bridge_release_range(uint64_t pa, uint64_t size)
{

	return (pcie_release_range(pa, size));
}

void
pcie_bridge_windows_give_back(struct pcie_bridge_windows *w)
{

	pcie_bridge_windows_release(w, pcie_bridge_release_range);
}

void
pcie_bridge_windows_attach(struct _device *dev, void *handle,
    const struct pcie_bridge_resolved *r, struct pcie_bridge_windows *w)
{
	struct pcie_crs_walk walk = { .windows = w, .refused = false };
	ACPI_STATUS status;
	int error;

	/* What was kept for this bridge before is given back, not lost. */
	pcie_bridge_windows_release(w, pcie_bridge_release_range);
	w->n = 0;
	if (!pcie_bridge_wants_keep(pcie_machine_claimed(),
	    r->props.windows))
		return;
	status = AcpiWalkResources(handle, "_CRS", pcie_bridge_windows_crs,
	    &walk);
	if (ACPI_FAILURE(status) && status != AE_NOT_FOUND) {
		device_printf(dev, "cannot read the windows of this host "
		    "bridge to keep them as asked: %s; they are mapped by the "
		    "rule\n", AcpiFormatException(status));
		w->n = 0;
		return;
	}
	if (walk.refused) {
		/* All or none: a bridge is kept whole, or mapped by the rule. */
		device_printf(dev, "%s; the windows of this host bridge are "
		    "mapped by the rule\n", walk.why == PCIE_BRIDGE_WINDOW_FULL ?
		    "this host bridge has more memory windows than can be kept" :
		    "a memory window of this host bridge wraps the address space");
		w->n = 0;
		return;
	}
	error = pcie_bridge_windows_keep(w, pcie_bridge_keep_range,
	    pcie_bridge_release_range);
	if (error != 0) {
		device_printf(dev, "cannot keep the windows of this host "
		    "bridge as asked (error %d); they are mapped by the rule\n",
		    error);
		w->n = 0;
	}
}
