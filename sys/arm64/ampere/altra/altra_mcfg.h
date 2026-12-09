/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The identity of the Ampere Altra; see ampere_altra(4) section 1. */

#ifndef	_ARM64_AMPERE_ALTRA_ALTRA_MCFG_H_
#define	_ARM64_AMPERE_ALTRA_ALTRA_MCFG_H_

#include <sys/types.h>

#include <arm64/arm64/pcie_device_platform.h>

/* The OEM ID field of an ACPI table header: six bytes. */
#define	AMPERE_ALTRA_OEM_ID_SIZE	6
/* The OEM table ID field of an ACPI table header: eight bytes. */
#define	AMPERE_ALTRA_OEM_TABLE_ID_SIZE	8

/* The OEM ID of the MCFG table of the Altra, at its full width. */
#define	AMPERE_ALTRA_MCFG_OEM_ID	"Ampere"
/* The OEM table ID of the MCFG table of the Altra, padded to its width. */
#define	AMPERE_ALTRA_MCFG_OEM_TABLE_ID	"Altra   "

/* Is this the MCFG header of an Altra?  The OEM revision is not looked at. */
static __inline bool
ampere_altra_match(const char *oem_id, const char *oem_table_id)
{

	return (__builtin_memcmp(oem_id, AMPERE_ALTRA_MCFG_OEM_ID,
	    AMPERE_ALTRA_OEM_ID_SIZE) == 0 &&
	    __builtin_memcmp(oem_table_id, AMPERE_ALTRA_MCFG_OEM_TABLE_ID,
	    AMPERE_ALTRA_OEM_TABLE_ID_SIZE) == 0);
}

/* Why the machine cannot be told: the firmware's table cannot be read. */
#define	AMPERE_ALTRA_MCFG_UNREADABLE	\
	"cannot map the MCFG table that the firmware lists; check the " \
	"firmware's ACPI tables"

/*
 * What the MCFG table of a machine says about it.  "found" is whether the
 * firmware hands over a table at all, "mapped" whether it could be read, and
 * the two identifiers are those of its header, looked at only if it was read.
 * A machine with no table is not an Altra; one whose table cannot be read is
 * not known to be one or not.
 */
static __inline struct arm64_pcie_detection
ampere_altra_detect_table(bool found, bool mapped, const char *oem_id,
    const char *oem_table_id)
{
	struct arm64_pcie_detection d = { ARM64_PCIE_DETECT_NO, NULL };

	if (!found)
		return (d);
	if (!mapped) {
		d.verdict = ARM64_PCIE_DETECT_UNKNOWN;
		d.reason = AMPERE_ALTRA_MCFG_UNREADABLE;
		return (d);
	}
	if (ampere_altra_match(oem_id, oem_table_id))
		d.verdict = ARM64_PCIE_DETECT_YES;
	return (d);
}

#endif	/* _ARM64_AMPERE_ALTRA_ALTRA_MCFG_H_ */
