/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the matcher of ACPI table identities: every byte of every
 * field, the revision, the padding, the widths that are read, the kinds that
 * are compared and the garbage that is not a platform.
 */

#include <sys/param.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <sys/platform_quirks.h>

#include "fixtures.h"
#include "weird_common.h"

#include "weird_matcher_common.h"

/* Every byte of the three header fields, set to every value. */
ATF_TC_WITHOUT_HEAD(weird_acpi_every_byte_of_every_field);
ATF_TC_BODY(weird_acpi_every_byte_of_every_field, tc)
{
	const struct platform_entry *const *table;
	struct platform_identity id;
	size_t count, r, pos, v;

	table = SET_BEGIN(platform_entry_set);
	count = SET_COUNT(platform_entry_set);
	for (r = 0; r < count; r++) {
		if (table[r]->match.kind != PMK_ACPI_OEM)
			continue;
		identity_of(&table[r]->match, &id);
		ATF_CHECK(platform_match_acpi_oem(&table[r]->match,
		    id.match.signature, id.match.oem_id, id.match.oem_table_id,
		    id.match.oem_revision));
		for (pos = 0; pos < PLATFORM_SIGNATURE_SIZE; pos++)
			for (v = 0; v < WEIRD_BYTE_VALUES; v++) {
				identity_of(&table[r]->match, &id);
				id.match.signature[pos] = (char)v;
				ATF_CHECK_MSG(platform_identity_matches(
				    &table[r]->match, &id) ==
				    ref_acpi(&table[r]->match, &id.match),
				    "row %zu signature byte %zu value %zu", r,
				    pos, v);
			}
		for (pos = 0; pos < PLATFORM_OEM_ID_SIZE; pos++)
			for (v = 0; v < WEIRD_BYTE_VALUES; v++) {
				identity_of(&table[r]->match, &id);
				id.match.oem_id[pos] = (char)v;
				ATF_CHECK_MSG(platform_identity_matches(
				    &table[r]->match, &id) ==
				    ref_acpi(&table[r]->match, &id.match),
				    "row %zu oem id byte %zu value %zu", r,
				    pos, v);
			}
		for (pos = 0; pos < PLATFORM_OEM_TABLE_ID_SIZE; pos++)
			for (v = 0; v < WEIRD_BYTE_VALUES; v++) {
				identity_of(&table[r]->match, &id);
				id.match.oem_table_id[pos] = (char)v;
				ATF_CHECK_MSG(platform_identity_matches(
				    &table[r]->match, &id) ==
				    ref_acpi(&table[r]->match, &id.match),
				    "row %zu table id byte %zu value %zu", r,
				    pos, v);
			}
	}
}

/*
 * The revision: the one of the row matches, and so do no other: the
 * values next to it, the extremes, and each single bit of the revision
 * flipped.
 */
ATF_TC_WITHOUT_HEAD(weird_acpi_revision);
ATF_TC_BODY(weird_acpi_revision, tc)
{
	const struct platform_entry *row;
	struct platform_identity id;
	uint32_t rev;
	u_int bit;

	row = registry_row(0);
	ATF_REQUIRE_EQ(row->match.kind, PMK_ACPI_OEM);
	identity_of(&row->match, &id);
	rev = row->match.oem_revision;
	id.match.oem_revision = rev;
	ATF_CHECK(platform_identity_matches(&row->match, &id));
	id.match.oem_revision = rev + 1;
	ATF_CHECK(!platform_identity_matches(&row->match, &id));
	id.match.oem_revision = rev - 1;
	ATF_CHECK(!platform_identity_matches(&row->match, &id));
	id.match.oem_revision = 0;
	ATF_CHECK_EQ(platform_identity_matches(&row->match, &id), rev == 0);
	id.match.oem_revision = UINT32_MAX;
	ATF_CHECK(!platform_identity_matches(&row->match, &id));
	for (bit = 0; bit < REVISION_BITS; bit++) {
		id.match.oem_revision = rev ^ (1U << bit);
		ATF_CHECK_MSG(!platform_identity_matches(&row->match, &id),
		    "revision bit %u", bit);
	}
}

/*
 * The padding of the table id: the table spells it with its padding,
 * so the unpadded spelling, the NUL padded one, every prefix of it padded
 * with NULs or with other characters, and every letter in another case
 * are not the table.
 */
ATF_TC_WITHOUT_HEAD(weird_acpi_padding_variants);
ATF_TC_BODY(weird_acpi_padding_variants, tc)
{
	const struct platform_entry *row;
	struct platform_identity id;
	size_t pad, c;

	row = registry_row(0);
	for (pad = 0; pad < PLATFORM_OEM_TABLE_ID_SIZE; pad++) {
		/* The prefix, then NULs. */
		identity_of(&row->match, &id);
		memset(id.match.oem_table_id, '\0',
		    sizeof(id.match.oem_table_id));
		memcpy(id.match.oem_table_id, row->match.oem_table_id, pad);
		ATF_CHECK_EQ(platform_identity_matches(&row->match, &id),
		    ref_acpi(&row->match, &id.match));
		ATF_CHECK(!platform_identity_matches(&row->match, &id));
		/* The prefix, then another character. */
		identity_of(&row->match, &id);
		memset(id.match.oem_table_id, '.',
		    PLATFORM_OEM_TABLE_ID_SIZE);
		memcpy(id.match.oem_table_id, row->match.oem_table_id, pad);
		ATF_CHECK(!platform_identity_matches(&row->match, &id));
	}
	for (c = 0; c < PLATFORM_OEM_TABLE_ID_SIZE; c++) {
		identity_of(&row->match, &id);
		id.match.oem_table_id[c] ^= ('a' - 'A');
		ATF_CHECK(!platform_identity_matches(&row->match, &id));
	}
	for (c = 0; c < PLATFORM_OEM_ID_SIZE; c++) {
		identity_of(&row->match, &id);
		id.match.oem_id[c] ^= ('a' - 'A');
		ATF_CHECK(!platform_identity_matches(&row->match, &id));
	}
	/* The NUL terminator of the stored field is not part of the field. */
	identity_of(&row->match, &id);
	id.match.oem_table_id[PLATFORM_OEM_TABLE_ID_SIZE] = 'x';
	id.match.oem_id[PLATFORM_OEM_ID_SIZE] = 'x';
	id.match.signature[PLATFORM_SIGNATURE_SIZE] = 'x';
	ATF_CHECK(platform_identity_matches(&row->match, &id));
}

/*
 * The fields of the other kinds are not compared: garbage in the SMBIOS
 * and device tree fields of an ACPI identity changes nothing, and garbage
 * in the ACPI fields of an SMBIOS or device tree identity changes nothing
 * either.
 */
ATF_TC_WITHOUT_HEAD(weird_only_the_fields_of_the_kind_count);
ATF_TC_BODY(weird_only_the_fields_of_the_kind_count, tc)
{
	struct platform_entry rows[3];
	struct platform_identity id, noisy;
	size_t acpi_from, smbios_from, fdt_from, i;
	char *b;
	u_int k;

	weird_seed(1);
	memset(rows, 0, sizeof(rows));
	rows[0].match.kind = PMK_ACPI_OEM;
	memcpy(rows[0].match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	memcpy(rows[0].match.oem_id, "Acme  ", PLATFORM_OEM_ID_SIZE);
	memcpy(rows[0].match.oem_table_id, "Board   ",
	    PLATFORM_OEM_TABLE_ID_SIZE);
	rows[0].match.oem_revision = 7;
	rows[1].match.kind = PMK_SMBIOS;
	strlcpy(rows[1].match.smbios_manufacturer, "Acme",
	    sizeof(rows[1].match.smbios_manufacturer));
	strlcpy(rows[1].match.smbios_product, "Board",
	    sizeof(rows[1].match.smbios_product));
	rows[2].match.kind = PMK_FDT_COMPAT;
	strlcpy(rows[2].match.compatible, "acme,board",
	    sizeof(rows[2].match.compatible));
	for (k = 0; k < nitems(rows); k++) {
		identity_of(&rows[k].match, &id);
		noisy = id;
		b = (char *)&noisy.match;
		acpi_from = offsetof(struct platform_match, signature);
		smbios_from = offsetof(struct platform_match,
		    smbios_manufacturer);
		fdt_from = offsetof(struct platform_match, compatible);
		/* Noise only where the kind does not look. */
		if (k != 0) {
			for (i = acpi_from; i < smbios_from; i++)
				b[i] = (char)weird_u32();
			noisy.compatible_len = weird_u32();
		}
		if (k != 1)
			for (i = smbios_from; i < fdt_from; i++)
				b[i] = (char)weird_u32();
		if (k != 2)
			for (i = fdt_from; i < sizeof(noisy.match); i++)
				b[i] = (char)weird_u32();
		if (k == 0)
			noisy.compatible_len = weird_u32();
		ATF_CHECK_MSG(platform_identity_matches(&rows[k].match,
		    &noisy) == 1, "kind %u", k);
		ATF_CHECK_EQ(platform_identity_matches(&rows[k].match, &id), 1);
	}
}

/*
 * Every kind of row against every kind of identity, including values that
 * are no kind: only a row and an identity of the same real kind can match,
 * and an empty identity of kind none matches nothing, rows of kind none
 * included.
 */
ATF_TC_WITHOUT_HEAD(weird_kind_matrix);
ATF_TC_BODY(weird_kind_matrix, tc)
{
	static const int kinds[] = { PMK_NONE, PMK_ACPI_OEM, PMK_SMBIOS,
	    PMK_FDT_COMPAT, PMK_FDT_COMPAT + 1, -1, INT32_MAX, INT32_MIN };
	struct platform_match row;
	struct platform_identity id;
	u_int a, b;
	int expect;

	for (a = 0; a < nitems(kinds); a++)
		for (b = 0; b < nitems(kinds); b++) {
			memset(&row, 0, sizeof(row));
			row.kind = (enum platform_match_kind)kinds[a];
			memcpy(row.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
			strlcpy(row.smbios_manufacturer, "M",
			    sizeof(row.smbios_manufacturer));
			strlcpy(row.smbios_product, "P",
			    sizeof(row.smbios_product));
			strlcpy(row.compatible, "m,p", sizeof(row.compatible));
			identity_of(&row, &id);
			id.match.kind = (enum platform_match_kind)kinds[b];
			expect = a == b && (kinds[a] == PMK_ACPI_OEM ||
			    kinds[a] == PMK_SMBIOS || kinds[a] == PMK_FDT_COMPAT);
			ATF_CHECK_MSG(platform_identity_matches(&row, &id) ==
			    expect, "row kind %d identity kind %d", kinds[a],
			    kinds[b]);
		}
	/* An all-zero identity of kind none and an all-zero row of kind none. */
	memset(&row, 0, sizeof(row));
	memset(&id, 0, sizeof(id));
	ATF_CHECK(!platform_identity_matches(&row, &id));
}

/*
 * The fields of an ACPI header are read over their widths and not a byte
 * more: each is put at the very end of a page followed by one that cannot
 * be read, with no terminator, in turn.
 */
ATF_TC_WITHOUT_HEAD(weird_acpi_reads_exactly_the_widths);
ATF_TC_BODY(weird_acpi_reads_exactly_the_widths, tc)
{
	const struct platform_entry *row;
	struct weird_guard gs, go, gt;

	row = registry_row(0);
	weird_guard_alloc(&gs, PLATFORM_SIGNATURE_SIZE);
	weird_guard_alloc(&go, PLATFORM_OEM_ID_SIZE);
	weird_guard_alloc(&gt, PLATFORM_OEM_TABLE_ID_SIZE);
	memcpy(gs.ptr, row->match.signature, PLATFORM_SIGNATURE_SIZE);
	memcpy(go.ptr, row->match.oem_id, PLATFORM_OEM_ID_SIZE);
	memcpy(gt.ptr, row->match.oem_table_id, PLATFORM_OEM_TABLE_ID_SIZE);
	ATF_CHECK(platform_match_acpi_oem(&row->match, gs.ptr, go.ptr, gt.ptr,
	    row->match.oem_revision));
	/* A mismatch in the first field stops the comparison early. */
	gs.ptr[0] ^= 1;
	ATF_CHECK(!platform_match_acpi_oem(&row->match, gs.ptr, go.ptr,
	    gt.ptr, row->match.oem_revision));
	gs.ptr[0] ^= 1;
	/* A mismatch in the last byte of the last field is found as well. */
	gt.ptr[PLATFORM_OEM_TABLE_ID_SIZE - 1] ^= 1;
	ATF_CHECK(!platform_match_acpi_oem(&row->match, gs.ptr, go.ptr,
	    gt.ptr, row->match.oem_revision));
	weird_guard_free(&gs);
	weird_guard_free(&go);
	weird_guard_free(&gt);
}

/* Random garbage identities against the real registry: never a match. */
ATF_TC_WITHOUT_HEAD(weird_garbage_identities);
ATF_TC_BODY(weird_garbage_identities, tc)
{

	check_garbage_identities();
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_acpi_every_byte_of_every_field);
	ATF_TP_ADD_TC(tp, weird_acpi_revision);
	ATF_TP_ADD_TC(tp, weird_acpi_padding_variants);
	ATF_TP_ADD_TC(tp, weird_only_the_fields_of_the_kind_count);
	ATF_TP_ADD_TC(tp, weird_kind_matrix);
	ATF_TP_ADD_TC(tp, weird_acpi_reads_exactly_the_widths);
	ATF_TP_ADD_TC(tp, weird_garbage_identities);
	return (atf_no_error());
}
