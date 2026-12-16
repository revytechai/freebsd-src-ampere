/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The table of the machines that are told from the identity of their MCFG
 * table, and what their host bridges need: pure, so that it can be tested from
 * userland.  A machine is a row of the table; the framework recognises it from
 * the OEM ID and the OEM table ID that the firmware puts in the header of its
 * MCFG table (pcie_mcfg_detect.h) and declares the properties below for every
 * host bridge that the table describes.  Supporting another machine that needs
 * the same is one row; see pcie_device_mappings(4).  The table is registered
 * with the platforms by the file of each architecture that has one
 * (sys/arm64/arm64/pcie_mcfg_quirks.c): another architecture that wants it
 * adds its own registration, which takes the fields below.
 */

#ifndef	_DEV_PCI_PCIE_MCFG_QUIRKS_H_
#define	_DEV_PCI_PCIE_MCFG_QUIRKS_H_

#include <sys/types.h>

#include <dev/pci/pcie_platform.h>

/* What the console calls the table of these machines. */
#define	PCIE_MCFG_QUIRK_NAME	"MCFG quirk table"

/*
 * What the firmware says about the table of a machine: the two fields of its
 * header, as strings of the full width of each field, with the padding that
 * the field has.  Each array has room for the terminator of a string of the
 * full width, so a row that is longer than its field does not compile, and one
 * that is shorter is zero filled and matches no firmware: the compare is of
 * the width of the field and never reads outside a row.
 */
struct pcie_mcfg_identity {
	char	oem_id[PCIE_OEM_ID_SIZE + 1];
	char	oem_table_id[PCIE_OEM_TABLE_ID_SIZE + 1];
};

/*
 * What every host bridge of the machines in the table needs: the aligned
 * dword read of its configuration space, and Device mappings of its windows.
 */
#define	PCIE_MCFG_QUIRK_BRIDGE_PROPS	\
	{ .ecam_read = PCIE_ECAM_MODE_ALIGNED_DWORD,	\
	  .windows = PCIE_WINDOWS_DEVICE }

/*
 * The machines: one row each.  The strings are what the firmware reports and
 * are compared as they are.  The OEM revision of the table is not looked at,
 * because the firmware sets it per table and a new firmware may change it.
 */
static const struct pcie_mcfg_identity pcie_mcfg_quirk_ids[] = {
	{ "Ampere", "Altra   " },
};

/* Is this identity one of the "n" rows of the table "ids"? */
static __inline bool
pcie_mcfg_identity_listed(const struct pcie_mcfg_identity *ids, size_t n,
    const char *oem_id, const char *oem_table_id)
{
	size_t i;

	for (i = 0; i < n; i++) {
		if (__builtin_memcmp(oem_id, ids[i].oem_id,
		    PCIE_OEM_ID_SIZE) == 0 &&
		    __builtin_memcmp(oem_table_id, ids[i].oem_table_id,
		    PCIE_OEM_TABLE_ID_SIZE) == 0)
			return (true);
	}
	return (false);
}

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

#endif	/* _DEV_PCI_PCIE_MCFG_QUIRKS_H_ */
