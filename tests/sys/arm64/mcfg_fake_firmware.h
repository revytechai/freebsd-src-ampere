/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * A made-up firmware for the tests of the recognition of a machine from its
 * MCFG table (pcie_mcfg_detect.h): the lookup, the mapping, the unmapping and
 * the reading of the two identifiers are fakes that count what was asked of
 * them, so that the whole path from the lookup to the verdict runs in a test.
 * A test program includes this after <atf-c.h> and uses every name.
 */

#ifndef	_TESTS_SYS_ARM64_MCFG_FAKE_FIRMWARE_H_
#define	_TESTS_SYS_ARM64_MCFG_FAKE_FIRMWARE_H_

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <arm64/arm64/pcie_mcfg_detect.h>

/* The physical address that the made-up firmware gives for the table. */
#define	FAKE_TABLE_PA		0x1000

/* The signature of the table that the machine is recognised from. */
#define	MCFG_SIGNATURE		"MCFG"

/* A value that the lookup never answers. */
#define	LOOKUP_NOT_AN_ANSWER	99

/* The identity of a table: the two fields of its header, at full width. */
struct fake_table {
	char	oem_id[ARM64_PCIE_OEM_ID_SIZE + 1];
	char	oem_table_id[ARM64_PCIE_OEM_TABLE_ID_SIZE + 1];
};

/* What the made-up firmware answers, and what the detection did with it. */
static enum acpi_table_lookup fake_answer;
static const struct fake_table *fake_table_mapped;
static bool fake_map_fails;
static u_int lookups, maps, unmaps, id_reads;
static char asked_signature[8];
static char mapped_signature[8];
static uint64_t mapped_pa;

static enum acpi_table_lookup
fake_lookup(const char *sig, uint64_t *pa)
{

	lookups++;
	strlcpy(asked_signature, sig, sizeof(asked_signature));
	*pa = FAKE_TABLE_PA;
	return (fake_answer);
}

static void *
fake_map(uint64_t pa, const char *sig)
{

	maps++;
	mapped_pa = pa;
	strlcpy(mapped_signature, sig, sizeof(mapped_signature));
	return (fake_map_fails ? NULL : (void *)(uintptr_t)fake_table_mapped);
}

static void
fake_unmap(void *table)
{

	ATF_CHECK(table == fake_table_mapped);
	unmaps++;
}

static void
fake_ids(const void *table, const char **oem_id, const char **oem_table_id)
{
	const struct fake_table *t = table;

	id_reads++;
	*oem_id = t->oem_id;
	*oem_table_id = t->oem_table_id;
}

static const struct arm64_pcie_mcfg_source fake_source = {
	.signature = MCFG_SIGNATURE,
	.lookup = fake_lookup,
	.map = fake_map,
	.unmap = fake_unmap,
	.ids = fake_ids,
};

/* Sets what the made-up firmware answers, and forgets what was asked. */
static void
fake_firmware(enum acpi_table_lookup answer, const struct fake_table *t,
    bool map_fails)
{

	fake_answer = answer;
	fake_table_mapped = t;
	fake_map_fails = map_fails;
	lookups = maps = unmaps = id_reads = 0;
	asked_signature[0] = mapped_signature[0] = '\0';
	mapped_pa = 0;
}

#endif	/* _TESTS_SYS_ARM64_MCFG_FAKE_FIRMWARE_H_ */
