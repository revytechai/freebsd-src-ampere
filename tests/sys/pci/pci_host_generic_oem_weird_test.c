/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Adversarial tests for the table of the OEM quirks of the generic PCIe host
 * bridge: every byte of every row, the padding, the rows against each other,
 * garbage, and the width that is read.  The random generator has a fixed seed;
 * PCI_QUIRKS_TEST_SEED=<number> in the environment replays another one.
 */

#include <sys/param.h>
#include <sys/mman.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pci_host_generic_quirks.h"

#include <atf-c.h>

#include "weird_pci_common.h"

/* The name of a table row, for the walks below. */
struct oem_row {
	const char	*oem_id;
	const char	*oem_table_id;
};

static const struct oem_row table_rows[] = {
	{ "MRVL  ", "CN9130  " },
	{ "MRVL  ", "CN913X  " },
	{ "MVEBU ", "ARMADA7K" },
	{ "MVEBU ", "ARMADA8K" },
	{ "MVEBU ", "CN9130  " },
	{ "MVEBU ", "CN9131  " },
	{ "MVEBU ", "CN9132  " },
};

/* The table, as the reference: does any row equal the ids, full width? */
static uint32_t
reference_quirks(const char *oem_id, const char *oem_table_id)
{
	u_int i;

	for (i = 0; i < nitems(table_rows); i++)
		if (memcmp(oem_id, table_rows[i].oem_id,
		    PCI_ACPI_OEM_ID_SIZE) == 0 &&
		    memcmp(oem_table_id, table_rows[i].oem_table_id,
		    PCI_ACPI_OEM_TABLE_ID_SIZE) == 0)
			return (PCIE_ECAM_DESIGNWARE_QUIRK);
	return (0);
}

/*
 * Every byte of both OEM fields of every row, set to each of the 256
 * values: the row matches when and only when the byte is the one of the
 * row.  Exact-width: the byte before the first and after the last byte
 * of a field are the neighbours, not the field.
 */
ATF_TC_WITHOUT_HEAD(weird_oem_every_byte_of_every_row);
ATF_TC_BODY(weird_oem_every_byte_of_every_row, tc)
{
	char id[PCI_ACPI_OEM_ID_SIZE], tid[PCI_ACPI_OEM_TABLE_ID_SIZE];
	u_int r, pos, v;
	uint32_t got;

	for (r = 0; r < nitems(table_rows); r++) {
		memcpy(id, table_rows[r].oem_id, sizeof(id));
		memcpy(tid, table_rows[r].oem_table_id, sizeof(tid));
		ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid),
		    PCIE_ECAM_DESIGNWARE_QUIRK);
		for (pos = 0; pos < sizeof(id); pos++) {
			for (v = 0; v < BYTE_VALUES; v++) {
				memcpy(id, table_rows[r].oem_id, sizeof(id));
				id[pos] = (char)v;
				got = pci_acpi_oem_quirks(id, tid);
				ATF_CHECK_MSG(got == reference_quirks(id, tid),
				    "row %u id byte %u value %u", r, pos, v);
			}
		}
		memcpy(id, table_rows[r].oem_id, sizeof(id));
		for (pos = 0; pos < sizeof(tid); pos++) {
			for (v = 0; v < BYTE_VALUES; v++) {
				memcpy(tid, table_rows[r].oem_table_id,
				    sizeof(tid));
				tid[pos] = (char)v;
				got = pci_acpi_oem_quirks(id, tid);
				ATF_CHECK_MSG(got == reference_quirks(id, tid),
				    "row %u table id byte %u value %u", r, pos,
				    v);
			}
		}
	}
}

/*
 * The padding of the fields: the table spells the ids with their space
 * padding, so the unpadded, the NUL padded, the short-padded and the
 * lower case spellings are not the table.  Each is built from every row.
 */
ATF_TC_WITHOUT_HEAD(weird_oem_padding_variants);
ATF_TC_BODY(weird_oem_padding_variants, tc)
{
	char id[PCI_ACPI_OEM_ID_SIZE], tid[PCI_ACPI_OEM_TABLE_ID_SIZE];
	size_t len, pad;
	u_int r, c;

	for (r = 0; r < nitems(table_rows); r++) {
		/*
		 * The table id with its trailing spaces turned into NULs,
		 * into other characters, and shortened by one to eight.
		 */
		len = PCI_ACPI_OEM_TABLE_ID_SIZE;
		while (len > 0 && table_rows[r].oem_table_id[len - 1] == ' ')
			len--;
		memcpy(id, table_rows[r].oem_id, sizeof(id));
		for (pad = len; pad < sizeof(tid); pad++) {
			memcpy(tid, table_rows[r].oem_table_id, sizeof(tid));
			tid[pad] = '\0';
			ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
			tid[pad] = '.';
			ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
		}
		/* Every prefix padded with NULs. */
		for (pad = 0; pad < sizeof(tid); pad++) {
			memset(tid, '\0', sizeof(tid));
			memcpy(tid, table_rows[r].oem_table_id, pad);
			ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
		}
		/* Lower case and mixed case of every letter. */
		for (c = 0; c < sizeof(tid); c++) {
			memcpy(tid, table_rows[r].oem_table_id, sizeof(tid));
			if (tid[c] >= 'A' && tid[c] <= 'Z') {
				tid[c] = (char)(tid[c] + ASCII_CASE_DISTANCE);
				ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
			}
		}
		memcpy(tid, table_rows[r].oem_table_id, sizeof(tid));
		for (c = 0; c < sizeof(id); c++) {
			memcpy(id, table_rows[r].oem_id, sizeof(id));
			if (id[c] >= 'A' && id[c] <= 'Z') {
				id[c] = (char)(id[c] + ASCII_CASE_DISTANCE);
				ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
			}
		}
		/* Ids swapped between the two fields' roles. */
		memcpy(id, table_rows[r].oem_id, sizeof(id));
		memcpy(tid, table_rows[r].oem_table_id, sizeof(tid));
		memcpy(id, tid, sizeof(id));
		ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
	}
}

/*
 * Rows combine across the fields only as rows: the id of one row with the
 * table id of another is a match only where a row has both.
 */
ATF_TC_WITHOUT_HEAD(weird_oem_cross_rows);
ATF_TC_BODY(weird_oem_cross_rows, tc)
{
	u_int a, b;

	for (a = 0; a < nitems(table_rows); a++)
		for (b = 0; b < nitems(table_rows); b++)
			ATF_CHECK_EQ(pci_acpi_oem_quirks(table_rows[a].oem_id,
			    table_rows[b].oem_table_id),
			    reference_quirks(table_rows[a].oem_id,
			    table_rows[b].oem_table_id));
}

/* Garbage headers: random ids against the reference, never a false match. */
ATF_TC_WITHOUT_HEAD(weird_oem_garbage);
ATF_TC_BODY(weird_oem_garbage, tc)
{
	char id[PCI_ACPI_OEM_ID_SIZE], tid[PCI_ACPI_OEM_TABLE_ID_SIZE];
	u_int i, j, matches;

	rng_seed();
	matches = 0;
	for (i = 0; i < RANDOM_CASES; i++) {
		for (j = 0; j < sizeof(id); j++)
			id[j] = (char)rng_u32();
		for (j = 0; j < sizeof(tid); j++)
			tid[j] = (char)rng_u32();
		ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid),
		    reference_quirks(id, tid));
		/* Near misses: a real row with a few random bytes. */
		memcpy(id, table_rows[i % nitems(table_rows)].oem_id,
		    sizeof(id));
		memcpy(tid, table_rows[i % nitems(table_rows)].oem_table_id,
		    sizeof(tid));
		if ((i & 1) != 0)
			id[rng_u32() % sizeof(id)] ^= (char)(1 + rng_u32() % (BYTE_VALUES - 1));
		if ((i & 2) != 0)
			tid[rng_u32() % sizeof(tid)] ^= (char)(1 + rng_u32() % (BYTE_VALUES - 1));
		if (pci_acpi_oem_quirks(id, tid) != 0)
			matches++;
		ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid),
		    reference_quirks(id, tid));
	}
	/* The walk did reach the table: a quarter of the near misses are exact. */
	ATF_CHECK(matches > 0);
}

/*
 * The comparison reads the fields over their width and not a byte more:
 * the ids are put at the very end of a page that is followed by a page
 * that cannot be read, with no terminator.  A read past the width is a
 * fault.
 */
ATF_TC_WITHOUT_HEAD(weird_oem_reads_exactly_the_width);
ATF_TC_BODY(weird_oem_reads_exactly_the_width, tc)
{
	long page;
	char *map, *id, *tid;
	u_int r;

	page = sysconf(_SC_PAGESIZE);
	ATF_REQUIRE(page > 0);
	map = mmap(NULL, GUARDED_PAGES * page, PROT_READ | PROT_WRITE,
	    MAP_ANON | MAP_PRIVATE, -1, 0);
	ATF_REQUIRE(map != MAP_FAILED);
	/* The guard page is the last one. */
	ATF_REQUIRE_EQ(mprotect(map + GUARD_PAGE * page, page, PROT_NONE), 0);
	/* The id ends exactly at the end of page 0 ... */
	id = map + page - PCI_ACPI_OEM_ID_SIZE;
	/* ... and the table id exactly at the guard page. */
	tid = map + GUARD_PAGE * page - PCI_ACPI_OEM_TABLE_ID_SIZE;
	for (r = 0; r < nitems(table_rows); r++) {
		memcpy(id, table_rows[r].oem_id, PCI_ACPI_OEM_ID_SIZE);
		memcpy(tid, table_rows[r].oem_table_id,
		    PCI_ACPI_OEM_TABLE_ID_SIZE);
		ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid),
		    PCIE_ECAM_DESIGNWARE_QUIRK);
		/* A mismatch in the first byte stops early; in the last, late. */
		tid[PCI_ACPI_OEM_TABLE_ID_SIZE - 1] ^= FLIP_BIT;
		ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
	}
	ATF_REQUIRE_EQ(munmap(map, GUARDED_PAGES * page), 0);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_oem_every_byte_of_every_row);
	ATF_TP_ADD_TC(tp, weird_oem_padding_variants);
	ATF_TP_ADD_TC(tp, weird_oem_cross_rows);
	ATF_TP_ADD_TC(tp, weird_oem_garbage);
	ATF_TP_ADD_TC(tp, weird_oem_reads_exactly_the_width);
	return (atf_no_error());
}
