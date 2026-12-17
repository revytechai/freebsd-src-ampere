/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The look for an ACPI table, the same for every architecture: three answers,
 * so that code that is told from the firmware's tables can say that it cannot
 * tell, rather than that the table is absent, when the table that the firmware
 * lists cannot be read.  The mapping is pmap_mapbios(), which every
 * architecture has; see pcie_mcfg_detect.h.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>

#include <vm/vm.h>
#include <vm/pmap.h>

#include <contrib/dev/acpica/include/acpi.h>
#include <contrib/dev/acpica/include/accommon.h>

#include <dev/acpica/acpivar.h>
#include <dev/acpica/acpi_lookup.h>

/* The first revision of the RSDP that has an XSDT (ACPI 2.0). */
#define	ACPI_LOOKUP_RSDP_XSDT_REVISION	2

/* Map a table, check its signature and its checksum, or answer NULL. */
void *
acpi_lookup_map_table(vm_paddr_t pa, const char *sig)
{
	ACPI_TABLE_HEADER *header;
	vm_size_t length;
	void *table;

	header = pmap_mapbios(pa, sizeof(ACPI_TABLE_HEADER));
	if (header == NULL)
		return (NULL);
	if (strncmp(header->Signature, sig, ACPI_NAMESEG_SIZE) != 0) {
		pmap_unmapbios(header, sizeof(ACPI_TABLE_HEADER));
		return (NULL);
	}
	length = header->Length;
	pmap_unmapbios(header, sizeof(ACPI_TABLE_HEADER));

	table = pmap_mapbios(pa, length);
	if (table == NULL)
		return (NULL);
	if (ACPI_FAILURE(AcpiUtChecksum(table, length))) {
		if (bootverbose)
			printf("ACPI: Failed checksum for table %s\n", sig);
#if (ACPI_CHECKSUM_ABORT)
		pmap_unmapbios(table, length);
		return (NULL);
#endif
	}
	return (table);
}

/* What looking at the header of one table of the XSDT found. */
enum acpi_probe {
	ACPI_PROBE_OTHER,	/* a table of another signature */
	ACPI_PROBE_MATCH,	/* the requested table */
	ACPI_PROBE_UNMAPPED	/* it cannot be told: the header does not map */
};

/* Is the table at this address the requested one? */
static enum acpi_probe
acpi_lookup_probe_table(vm_paddr_t address, const char *sig)
{
	ACPI_TABLE_HEADER *table;

	table = pmap_mapbios(address, sizeof(ACPI_TABLE_HEADER));
	if (table == NULL) {
		if (bootverbose)
			printf("ACPI: Failed to map table at 0x%jx\n",
			    (uintmax_t)address);
		return (ACPI_PROBE_UNMAPPED);
	}
	if (strncmp(table->Signature, sig, ACPI_NAMESEG_SIZE) != 0) {
		pmap_unmapbios(table, sizeof(ACPI_TABLE_HEADER));
		return (ACPI_PROBE_OTHER);
	}
	pmap_unmapbios(table, sizeof(ACPI_TABLE_HEADER));
	return (ACPI_PROBE_MATCH);
}

/*
 * Look for the requested table.  Three answers.  ABSENT: ACPI is disabled,
 * there is no RSDP, the revision of the RSDP is not supported, or the XSDT
 * lists no such table.  UNREADABLE: the firmware lists a table that cannot be
 * read, because the RSDP, the XSDT or the table fails to map or to check.
 * FOUND: the table is there, and its physical address is in "pa".  Only the
 * first table of that signature is looked at.  The look is made on every
 * machine, so a revision of the RSDP that has no XSDT, which is no failure,
 * is said only on a verbose boot: a machine that needs nothing from the look
 * boots as it always did.
 */
enum acpi_table_lookup
acpi_lookup_table(const char *sig, vm_paddr_t *pa)
{
	ACPI_PHYSICAL_ADDRESS rsdp_ptr;
	ACPI_TABLE_RSDP *rsdp;
	ACPI_TABLE_XSDT *xsdt;
	ACPI_TABLE_HEADER *table;
	vm_paddr_t addr;
	enum acpi_probe probe;
	bool unmapped;
	int i, count;

	if (resource_disabled("acpi", 0))
		return (ACPI_TABLE_LOOKUP_ABSENT);

	/*
	 * Map in the RSDP.  Since ACPI uses AcpiOsMapMemory() which in turn
	 * calls pmap_mapbios() to find the RSDP, we assume that we can use
	 * pmap_mapbios() to map the RSDP.
	 */
	if ((rsdp_ptr = AcpiOsGetRootPointer()) == 0)
		return (ACPI_TABLE_LOOKUP_ABSENT);
	rsdp = pmap_mapbios(rsdp_ptr, sizeof(ACPI_TABLE_RSDP));
	if (rsdp == NULL) {
		printf("ACPI: Failed to map RSDP\n");
		return (ACPI_TABLE_LOOKUP_UNREADABLE);
	}

	addr = 0;
	unmapped = false;
	if (rsdp->Revision >= ACPI_LOOKUP_RSDP_XSDT_REVISION &&
	    rsdp->XsdtPhysicalAddress != 0) {
		/*
		 * AcpiOsGetRootPointer only verifies the checksum for
		 * the version 1.0 portion of the RSDP.  Version 2.0 has
		 * an additional checksum that we verify first.
		 */
		if (AcpiUtChecksum((UINT8 *)rsdp, ACPI_RSDP_XCHECKSUM_LENGTH)) {
			printf("ACPI: RSDP failed extended checksum\n");
			pmap_unmapbios(rsdp, sizeof(ACPI_TABLE_RSDP));
			return (ACPI_TABLE_LOOKUP_UNREADABLE);
		}
		xsdt = acpi_lookup_map_table(rsdp->XsdtPhysicalAddress,
		    ACPI_SIG_XSDT);
		if (xsdt == NULL) {
			printf("ACPI: Failed to map XSDT\n");
			pmap_unmapbios(rsdp, sizeof(ACPI_TABLE_RSDP));
			return (ACPI_TABLE_LOOKUP_UNREADABLE);
		}
		count = xsdt->Header.Length > sizeof(ACPI_TABLE_HEADER) ?
		    (xsdt->Header.Length - sizeof(ACPI_TABLE_HEADER)) /
		    sizeof(UINT64) : 0;
		for (i = 0; i < count; i++) {
			probe = acpi_lookup_probe_table(
			    xsdt->TableOffsetEntry[i], sig);
			if (probe == ACPI_PROBE_MATCH) {
				addr = xsdt->TableOffsetEntry[i];
				break;
			}
			if (probe == ACPI_PROBE_UNMAPPED)
				unmapped = true;
		}
		pmap_unmapbios(xsdt, xsdt->Header.Length);
	} else if (bootverbose) {
		printf("ACPI: Unsupported RSDP version %d and XSDT %#lx\n",
		    rsdp->Revision, rsdp->XsdtPhysicalAddress);
	}
	pmap_unmapbios(rsdp, sizeof(ACPI_TABLE_RSDP));

	if (addr == 0)
		return (unmapped ? ACPI_TABLE_LOOKUP_UNREADABLE :
		    ACPI_TABLE_LOOKUP_ABSENT);

	/*
	 * Verify that we can map the full table and that its checksum is
	 * correct, etc.
	 */
	table = acpi_lookup_map_table(addr, sig);
	if (table == NULL)
		return (ACPI_TABLE_LOOKUP_UNREADABLE);
	pmap_unmapbios(table, ((ACPI_TABLE_HEADER *)table)->Length);

	*pa = addr;
	return (ACPI_TABLE_LOOKUP_FOUND);
}
