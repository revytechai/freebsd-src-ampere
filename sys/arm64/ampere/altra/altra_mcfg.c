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
static bool
altra_mcfg_detect(void)
{
#ifdef DEV_ACPI
	ACPI_TABLE_HEADER *mcfg;
	vm_paddr_t physaddr;
	bool altra;

	if (arm64_bus_method != ARM64_BUS_ACPI)
		return (false);
	physaddr = acpi_find_table(ACPI_SIG_MCFG);
	if (physaddr == 0)
		return (false);
	mcfg = acpi_map_table(physaddr, ACPI_SIG_MCFG);
	if (mcfg == NULL) {
		printf("Ampere Altra: cannot read the MCFG table; "
		    "see ampere_altra(4) section 1\n");
		return (false);
	}
	altra = ampere_altra_match(mcfg->OemId, mcfg->OemTableId);
	acpi_unmap_table(mcfg);
	return (altra);
#else
	return (false);
#endif
}

static const struct arm64_pcie_platform altra_mcfg_platform = {
	.name = "Ampere Altra",
	.knob_doc = "ampere_altra(4) section 6",
	.detect = altra_mcfg_detect,
};
ARM64_PCIE_PLATFORM(altra_mcfg_platform);
