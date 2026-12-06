/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The identity of the platform on an ACPI boot: the header of the MCFG
 * table, which is the table that says where the PCIe configuration space
 * is.
 */

#include "opt_acpi.h"

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/platform_quirks.h>

#ifdef DEV_ACPI
#include <contrib/dev/acpica/include/acpi.h>

/* ACPICA table instances count from one. */
#define	PQ_ACPI_TABLE_FIRST_INSTANCE	1
#endif

/*
 * The identity from the MCFG table.  Only called when the nexus has said
 * that the ACPI tables are usable: on a device tree boot ACPICA was never
 * initialised and is not called.  AcpiGetTableHeader() copies the header
 * out of the root table list and takes no table reference, so there is
 * nothing to put back.
 */
int
platform_identity_acpi(struct platform_identity *id)
{
#ifdef DEV_ACPI
	ACPI_TABLE_HEADER hdr;
	ACPI_STATUS status;

	status = AcpiGetTableHeader(ACPI_SIG_MCFG, PQ_ACPI_TABLE_FIRST_INSTANCE,
	    &hdr);
	if (status == AE_NOT_FOUND) {
		printf("platform: no ACPI MCFG table: the platform "
		    "cannot be identified; check the firmware\n");
		return (PQ_LOOKUP_ABSENT);
	}
	if (ACPI_FAILURE(status)) {
		/*
		 * The diagnosis; the line at boot says what is done about
		 * it.
		 */
		printf("platform: the ACPI MCFG table could not be "
		    "read (%s); check the firmware\n",
		    AcpiFormatException(status));
		return (PQ_LOOKUP_FAILED);
	}
	memcpy(id->match.signature, hdr.Signature, PLATFORM_SIGNATURE_SIZE);
	memcpy(id->match.oem_id, hdr.OemId, PLATFORM_OEM_ID_SIZE);
	memcpy(id->match.oem_table_id, hdr.OemTableId,
	    PLATFORM_OEM_TABLE_ID_SIZE);
	id->match.oem_revision = hdr.OemRevision;
	id->match.kind = PMK_ACPI_OEM;
	return (PQ_LOOKUP_FOUND);
#else
	return (PQ_LOOKUP_ABSENT);
#endif
}
