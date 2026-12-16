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
 * host bridge that the table describes.  The rows are in
 * pcie_mcfg_quirks_table.h; supporting another machine that needs the same is
 * one row there; see pcie_device_mappings(4).  The table is registered with
 * the platforms once, in sys/dev/pci/pcie_mcfg_quirks.c, so every
 * architecture that has an ACPI MCFG table gets it: a machine is recognised
 * from its firmware, not from its architecture.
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
 * full width, so a row that is longer than its field is a compiler
 * diagnostic, and one that is shorter is zero filled and matches no firmware:
 * the compare is of the width of the field and never reads outside a row.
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

#endif	/* _DEV_PCI_PCIE_MCFG_QUIRKS_H_ */
