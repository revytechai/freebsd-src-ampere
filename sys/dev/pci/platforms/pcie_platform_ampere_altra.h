/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The Ampere Altra, as a platform of the PCIe host bridge framework: the
 * identity its firmware puts in the header of its MCFG table, the host bridges
 * of that table that it claims, and what each of them needs.  Pure, so that
 * it can be tested from userland; the registration is in
 * pcie_platform_ampere_altra.c.  This file and that one are the whole of the
 * platform; see pcie_device_mappings(4).
 */

#ifndef	_DEV_PCI_PLATFORMS_PCIE_PLATFORM_AMPERE_ALTRA_H_
#define	_DEV_PCI_PLATFORMS_PCIE_PLATFORM_AMPERE_ALTRA_H_

#include <dev/pci/pcie_mcfg_quirks.h>
#include <dev/pci/pcie_platform.h>

/* What the console calls the platform. */
#define	PCIE_AMPERE_ALTRA_NAME	"Ampere Altra"

/*
 * The machines of the platform: the OEM ID and the OEM table ID of the MCFG
 * table, as the firmware reports them and compared as they are.  The OEM
 * revision of the table is not looked at, because the firmware sets it per
 * table and a new firmware may change it.
 */
static const struct pcie_mcfg_identity pcie_ampere_altra_ids[] = {
	{ "Ampere", "Altra   " },
};

/* Is this the MCFG header of an Ampere Altra? */
static __inline bool
pcie_ampere_altra_match(const char *oem_id, const char *oem_table_id)
{

	return (pcie_mcfg_identity_listed(pcie_ampere_altra_ids,
	    sizeof(pcie_ampere_altra_ids) / sizeof(pcie_ampere_altra_ids[0]),
	    oem_id, oem_table_id));
}

/*
 * Is this host bridge the platform's?  Every bridge that the MCFG table of an
 * Ampere Altra describes is, whatever its segment and bus range, and no other
 * is: the identity of the table is the whole of the claim.
 */
static __inline bool
pcie_ampere_altra_claims_bridge(const struct pcie_bridge_id *id)
{

	return (pcie_ampere_altra_match(id->oem_id, id->oem_table_id));
}

/*
 * The platform as it registers, but for its detection of the machine, which
 * only the kernel has: its name, which bridges it claims, and what each needs
 * (the aligned dword read of its configuration space and the Device
 * mappings of its windows).  The file that
 * registers the platform and the test take these fields from here, so a field
 * or a property that is dropped fails the test.
 */
#define	PCIE_AMPERE_ALTRA_PLATFORM_FIELDS	\
	.name = PCIE_AMPERE_ALTRA_NAME,	\
	.claims_bridge = pcie_ampere_altra_claims_bridge,	\
	.props = { .ecam_read = PCIE_ECAM_MODE_ALIGNED_DWORD,	\
	    .windows = PCIE_WINDOWS_DEVICE }

#endif	/* _DEV_PCI_PLATFORMS_PCIE_PLATFORM_AMPERE_ALTRA_H_ */
