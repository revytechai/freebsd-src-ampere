/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 */

/* Run the kernel lookup with an in-memory firmware and a fallible mapper. */
#include <sys/param.h>
#include <atf-c.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
/* Use ACPICA declarations instead of inline no-op debug stubs. */
#define ACPI_DEBUG_OUTPUT
#include <contrib/dev/acpica/include/acpi.h>
#include <dev/acpica/acpi_lookup.h>

static ACPI_TABLE_RSDP root;
static ACPI_TABLE_XSDT index_table;
static struct {
	ACPI_TABLE_MCFG table;
	ACPI_MCFG_ALLOCATION entry;
} config;
static bool exhausted, bootverbose;
static unsigned int live, invalid;

#define	PA(ptr)	((vm_paddr_t)(uintptr_t)(ptr))
#define	resource_disabled(name, unit)	false
#define	AcpiOsGetRootPointer()	PA(&root)

static UINT8
AcpiUtChecksum(UINT8 *data, UINT32 size)
{
	UINT8 sum = 0;

	while (size-- != 0)
		sum += *data++;
	return (sum);
}

static void *
pmap_try_mapbios(vm_paddr_t pa, vm_size_t size)
{
	vm_size_t capacity;

	if (pa == PA(&root))
		capacity = sizeof(root);
	else if (pa == PA(&index_table))
		capacity = sizeof(index_table);
	else if (pa == PA(&config))
		capacity = sizeof(config);
	else
		capacity = 0;
	if (size < sizeof(ACPI_TABLE_HEADER) || size > capacity) {
		invalid++;
		return (NULL);
	}
	if (exhausted && size == sizeof(index_table))
		return (NULL);
	live++;
	return ((void *)(uintptr_t)pa);
}

static void
pmap_unmapbios(void *table __unused, vm_size_t size __unused)
{

	ATF_REQUIRE(live != 0);
	live--;
}

/* The public header declares the kernel entry points only under _KERNEL. */
void *acpi_lookup_map_table(vm_paddr_t, const char *);
enum acpi_table_lookup acpi_lookup_table(const char *, vm_paddr_t *);

#include <dev/acpica/acpi_lookup.c>

static void
check_lookup(enum acpi_table_lookup expected)
{
	vm_paddr_t result = 0;

	root.ExtendedChecksum -= AcpiUtChecksum((UINT8 *)&root, sizeof(root));
	index_table.Header.Checksum -= AcpiUtChecksum((UINT8 *)&index_table,
	    sizeof(index_table));
	config.table.Header.Checksum -= AcpiUtChecksum((UINT8 *)&config,
	    sizeof(config));
	invalid = 0;
	ATF_CHECK_EQ(expected, acpi_lookup_table(ACPI_SIG_MCFG, &result));
	ATF_CHECK_EQ(0, invalid);
	ATF_CHECK_EQ(0, live);
	if (expected == ACPI_TABLE_LOOKUP_FOUND)
		ATF_CHECK_EQ(PA(&config), result);
}

ATF_TC_WITHOUT_HEAD(early_table_bounds);
ATF_TC_BODY(early_table_bounds, tc)
{

	root.Revision = ACPI_LOOKUP_RSDP_XSDT_REVISION;
	root.Length = sizeof(root);
	root.XsdtPhysicalAddress = PA(&index_table);
	memcpy(index_table.Header.Signature, ACPI_SIG_XSDT, ACPI_NAMESEG_SIZE);
	index_table.Header.Length = sizeof(index_table);
	index_table.TableOffsetEntry[0] = PA(&config);
	memcpy(config.table.Header.Signature, ACPI_SIG_MCFG, ACPI_NAMESEG_SIZE);
	config.table.Header.Length = sizeof(config);
	check_lookup(ACPI_TABLE_LOOKUP_FOUND);
	exhausted = true;
	check_lookup(ACPI_TABLE_LOOKUP_UNREADABLE);
	exhausted = false;
	index_table.Header.Length = UINT32_MAX;
	check_lookup(ACPI_TABLE_LOOKUP_UNREADABLE);
	index_table.Header.Length = sizeof(ACPI_TABLE_HEADER) - 1;
	check_lookup(ACPI_TABLE_LOOKUP_UNREADABLE);
	index_table.Header.Length = sizeof(index_table) - 1;
	check_lookup(ACPI_TABLE_LOOKUP_UNREADABLE);
	index_table.Header.Length = sizeof(index_table);
	index_table.TableOffsetEntry[0] = UINT64_MAX;
	check_lookup(ACPI_TABLE_LOOKUP_UNREADABLE);
	index_table.TableOffsetEntry[0] = PA(&config);
	config.table.Header.Length = sizeof(config) - 1;
	check_lookup(ACPI_TABLE_LOOKUP_UNREADABLE);
	config.table.Header.Length = sizeof(ACPI_TABLE_HEADER);
	check_lookup(ACPI_TABLE_LOOKUP_UNREADABLE);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, early_table_bounds);
	return (atf_no_error());
}
