/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Registers the Ampere Altra, which is recognised from its MCFG table, with
 * the PCIe platforms; see ampere_altra(4).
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

#include <machine/machdep.h>

#include <arm64/arm64/pcie_mcfg_detect.h>
#include <arm64/arm64/pcie_platform.h>
#include <arm64/ampere/altra/altra_mcfg.h>

/*
 * The detection takes its functions with the types of the test, which are
 * fixed width; the kernel's own take a physical address of the same size.
 */
CTASSERT(sizeof(vm_paddr_t) == sizeof(uint64_t));

#ifdef DEV_ACPI
/* The OEM ID and the OEM table ID of a table that was mapped. */
static void
altra_mcfg_ids(const void *table, const char **oem_id,
    const char **oem_table_id)
{
	const ACPI_TABLE_HEADER *hdr = table;

	*oem_id = hdr->OemId;
	*oem_table_id = hdr->OemTableId;
}

static const struct arm64_pcie_mcfg_source altra_mcfg_kernel_source = {
	.signature = ACPI_SIG_MCFG,
	.lookup = acpi_lookup_table,
	.map = acpi_map_table,
	.unmap = acpi_unmap_table,
	.ids = altra_mcfg_ids,
};
#endif

/* Reads the MCFG table of the machine: is this an Altra? */
static struct arm64_pcie_detection
altra_mcfg_detect(void)
{
#ifdef DEV_ACPI
	if (arm64_bus_method == ARM64_BUS_ACPI)
		return (arm64_pcie_mcfg_detect_from(&altra_mcfg_kernel_source,
		    ampere_altra_match));
#endif
	return ((struct arm64_pcie_detection){ ARM64_PCIE_DETECT_NO, NULL });
}

static const struct arm64_pcie_platform altra_mcfg_platform = {
	AMPERE_ALTRA_PLATFORM_FIELDS,
	.detect = altra_mcfg_detect,
};
ARM64_PCIE_PLATFORM(altra_mcfg_platform);
