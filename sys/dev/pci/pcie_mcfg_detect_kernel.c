/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The detection of a platform that is recognised from the identity of its MCFG
 * table (pcie_mcfg_quirks.h): the kernel's lookup, mapping and reading of the
 * table, written once for every platform and every architecture that has an
 * ACPI MCFG table.  See pcie_device_mappings(4).
 */

#include "opt_acpi.h"

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/bus.h>	/* first: acpivar.h uses its types */

#ifdef DEV_ACPI
#include <contrib/dev/acpica/include/acpi.h>
#include <dev/acpica/acpivar.h>
#endif

#include <dev/acpica/acpi_lookup.h>
#include <dev/pci/pcie_mcfg_detect.h>
#include <dev/pci/pcie_mcfg_quirks.h>
#include <dev/pci/pcie_platform.h>

/*
 * The detection takes its functions with the types of the test, which are
 * fixed width; the kernel's own take a physical address of the same size.
 */
CTASSERT(sizeof(vm_paddr_t) == sizeof(uint64_t));

#ifdef DEV_ACPI
/* The OEM ID and the OEM table ID of a table that was mapped. */
static void
pcie_mcfg_quirk_ids_of(const void *table, const char **oem_id,
    const char **oem_table_id)
{
	const ACPI_TABLE_HEADER *hdr = table;

	*oem_id = hdr->OemId;
	*oem_table_id = hdr->OemTableId;
}

static const struct pcie_mcfg_source pcie_mcfg_quirk_kernel_source = {
	.signature = ACPI_SIG_MCFG,
	.lookup = acpi_lookup_table,
	.map = acpi_map_table,
	.unmap = acpi_unmap_table,
	.ids = pcie_mcfg_quirk_ids_of,
};
#endif

/* Reads the MCFG table of the machine: is it the platform's, by "match"? */
struct pcie_detection
pcie_mcfg_detect_kernel(bool (*match)(const char *, const char *))
{
#ifdef DEV_ACPI
	return (pcie_mcfg_detect_from(&pcie_mcfg_quirk_kernel_source, match));
#else
	return ((struct pcie_detection){ PCIE_DETECT_NO, NULL });
#endif
}
