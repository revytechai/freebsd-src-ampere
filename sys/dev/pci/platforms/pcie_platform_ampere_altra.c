/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The registration of the Ampere Altra with the PCIe host bridge framework.
 * The identity, the claim and the properties are in
 * pcie_platform_ampere_altra.h; the detection of the machine is the
 * framework's own, over this platform's identity.  See
 * pcie_device_mappings(4).
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>

#include <dev/pci/pcie_mcfg_quirks.h>
#include <dev/pci/pcie_platform.h>
#include <dev/pci/platforms/pcie_platform_ampere_altra.h>

/* Reads the MCFG table of the machine: is it an Ampere Altra's? */
static struct pcie_detection
pcie_ampere_altra_detect(void)
{

	return (pcie_mcfg_detect_kernel(pcie_ampere_altra_match));
}

static const struct pcie_platform pcie_ampere_altra_platform = {
	PCIE_AMPERE_ALTRA_PLATFORM_FIELDS,
	.detect = pcie_ampere_altra_detect,
};
PCIE_PLATFORM(pcie_ampere_altra_platform);
