/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The machines of the MCFG quirk table: one row each, and the platform that
 * claims the host bridges of the machines in it.  This is the data of the
 * framework in pcie_mcfg_quirks.h, in a file of its own, so that supporting
 * another machine that needs the same is a row here and nothing else.  It is
 * included by sys/dev/pci/pcie_mcfg_quirks.c, which registers the table, and
 * by the tests.  See pcie_device_mappings(4).
 */

#ifndef	_DEV_PCI_PCIE_MCFG_QUIRKS_TABLE_H_
#define	_DEV_PCI_PCIE_MCFG_QUIRKS_TABLE_H_

#include <dev/pci/pcie_mcfg_quirks.h>

/*
 * The machines.  The strings are what the firmware reports and are compared
 * as they are.  The OEM revision of the table is not looked at, because the
 * firmware sets it per table and a new firmware may change it.
 */
static const struct pcie_mcfg_identity pcie_mcfg_quirk_ids[] = {
	{ "Ampere", "Altra   " },
};

/* Is this the MCFG header of a machine of the table? */
static __inline bool
pcie_mcfg_quirk_match(const char *oem_id, const char *oem_table_id)
{

	return (pcie_mcfg_identity_listed(pcie_mcfg_quirk_ids,
	    sizeof(pcie_mcfg_quirk_ids) / sizeof(pcie_mcfg_quirk_ids[0]),
	    oem_id, oem_table_id));
}

/*
 * Is this host bridge one of the table's?  Every bridge that the table of a
 * listed machine describes is, whatever its segment and bus range, and no
 * other is: the identity of the table is the whole of the claim, so any
 * number of allocations of the table, in any number of segments, are covered.
 */
static __inline bool
pcie_mcfg_quirk_claims_bridge(const struct pcie_bridge_id *id)
{

	return (pcie_mcfg_quirk_match(id->oem_id, id->oem_table_id));
}

/*
 * The platform as it registers, but for its detection of the machine, which
 * only the kernel has: its name, which bridges it claims, and what each needs.
 * The file that registers the platform and a test that registers a platform
 * of its own both take these fields from here, so one that is dropped from
 * here, or from the properties, fails the test.
 */
#define	PCIE_MCFG_QUIRK_PLATFORM_FIELDS	\
	.name = PCIE_MCFG_QUIRK_NAME,	\
	.claims_bridge = pcie_mcfg_quirk_claims_bridge,	\
	.props = PCIE_MCFG_QUIRK_BRIDGE_PROPS

#endif	/* _DEV_PCI_PCIE_MCFG_QUIRKS_TABLE_H_ */
