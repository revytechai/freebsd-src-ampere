/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* Recognises the Ampere Altra from the MCFG table; see ampere_altra(4). */

#include "opt_acpi.h"

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/bus.h>

#ifdef DEV_ACPI
#include <contrib/dev/acpica/include/acpi.h>
#include <dev/acpica/acpivar.h>
#endif

#include <machine/machdep.h>

#include <arm64/arm64/pcie_device_platform.h>
#include <arm64/ampere/altra/altra_mcfg.h>

/* Reads the MCFG table of the machine: is this an Altra? */
static struct arm64_pcie_detection
altra_mcfg_detect(void)
{
	struct arm64_pcie_detection d = { ARM64_PCIE_DETECT_NO, NULL };
#ifdef DEV_ACPI
	ACPI_TABLE_HEADER *mcfg;
	vm_paddr_t physaddr;

	if (arm64_bus_method != ARM64_BUS_ACPI)
		return (d);
	physaddr = acpi_find_table(ACPI_SIG_MCFG);
	mcfg = physaddr != 0 ? acpi_map_table(physaddr, ACPI_SIG_MCFG) : NULL;
	d = ampere_altra_detect_table(physaddr != 0, mcfg != NULL,
	    mcfg != NULL ? mcfg->OemId : NULL,
	    mcfg != NULL ? mcfg->OemTableId : NULL);
	if (mcfg != NULL)
		acpi_unmap_table(mcfg);
#endif
	return (d);
}

static const struct arm64_pcie_platform altra_mcfg_platform = {
	.name = "Ampere Altra",
	.detect = altra_mcfg_detect,
};
ARM64_PCIE_PLATFORM(altra_mcfg_platform);
