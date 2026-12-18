/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What a platform needs to be told from the identity of its MCFG table: pure,
 * so that it can be tested from userland.  A platform is a machine whose
 * firmware puts an OEM ID and an OEM table ID in the header of its MCFG table
 * (pcie_mcfg_detect.h); it lists them as rows of its own, compares them with
 * pcie_mcfg_identity_listed(), and registers itself with PCIE_PLATFORM(),
 * with its own properties.  The framework holds no platform: the data of a
 * platform is one file in sys/dev/pci/platforms/, and a second platform is one
 * file more, its tests and one line of sys/conf/files; see
 * pcie_device_mappings(4).
 */

#ifndef	_DEV_PCI_PCIE_MCFG_QUIRKS_H_
#define	_DEV_PCI_PCIE_MCFG_QUIRKS_H_

#include <sys/types.h>

#include <dev/pci/pcie_platform.h>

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

#ifdef _KERNEL
/*
 * Read the MCFG table of the machine and ask "match" whether it is the
 * platform's: for the detect function of a platform.  Where the kernel has no
 * ACPI the answer is that it is not.  It is in
 * sys/dev/pci/pcie_mcfg_detect_kernel.c, so that no platform repeats it.
 */
struct pcie_detection pcie_mcfg_detect_kernel(bool (*match)(const char *,
    const char *));
#endif

#endif	/* _DEV_PCI_PCIE_MCFG_QUIRKS_H_ */
