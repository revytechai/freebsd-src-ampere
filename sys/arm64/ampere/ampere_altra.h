/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The identity of the Ampere Altra; see ampere_altra(4) section 1. */

#ifndef	_ARM64_AMPERE_ALTRA_H_
#define	_ARM64_AMPERE_ALTRA_H_

#include <sys/types.h>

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

#ifdef _KERNEL
/* Reads the MCFG table of the machine: is this an Altra? */
bool	ampere_altra_detect(void);
#endif

#endif	/* _ARM64_AMPERE_ALTRA_H_ */
