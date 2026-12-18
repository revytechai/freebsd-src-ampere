/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What a look for an ACPI table finds: three answers, not two.  The look
 * itself is the architecture's (acpi_lookup_table(), where it has one); the
 * answers are the same for every architecture, so that code that is told
 * from the firmware's tables can be written once and tested from userland.
 */

#ifndef	_DEV_ACPICA_ACPI_LOOKUP_H_
#define	_DEV_ACPICA_ACPI_LOOKUP_H_

#include <sys/types.h>

/* What a look for an ACPI table found. */
enum acpi_table_lookup {
	ACPI_TABLE_LOOKUP_ABSENT = 0,	/* the firmware lists no such table */
	ACPI_TABLE_LOOKUP_UNREADABLE,	/* it lists one that cannot be read */
	ACPI_TABLE_LOOKUP_FOUND		/* the table is there, and readable */
};

#ifdef _KERNEL
/*
 * Look for the table with signature "sig" and give its physical address in
 * "pa" where it is found.
 */
enum acpi_table_lookup acpi_lookup_table(const char *sig, vm_paddr_t *pa);
/*
 * Map a table at "pa", check its signature and its checksum, or answer NULL.
 * The one mapping of a table: the architectures' acpi_map_table() and the
 * lookup above both use it.
 */
void *acpi_lookup_map_table(vm_paddr_t pa, const char *sig);
#endif

#endif	/* _DEV_ACPICA_ACPI_LOOKUP_H_ */
