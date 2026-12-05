/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Adversarial tests for the matcher of the platform quirk registry:
 * every byte of every field of every row, short, unterminated and near
 * miss strings, every padding variant, every kind of identity against
 * every kind of row, random tables, and the rows of the registry as the
 * data they are.  Each test compares the matcher with a reference written
 * here from the rules of the header, not from its code.
 */

#include <sys/param.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <sys/platform_quirks.h>

#include "weird_common.h"

#define	RANDOM_CASES		20000
#define	FIELD_PROBES		4
#define	REVISION_BITS		32
#define	MAX_ROWS		6
#define	POOL_SIZE		5
#define	PROPERTY_MAX		(PLATFORM_FDT_COMPAT_SIZE - 1)
#define	ALPHABET_PICK		8
/* A "compatible" string that is long enough for the property to be long. */
#define	LONG_STRING		96

/* An identity that is the one of a row, field for field. */
static void
identity_of(const struct platform_match *row, struct platform_identity *id)
{

	memset(id, 0, sizeof(*id));
	id->match = *row;
	id->compatible_len = strlen(row->compatible) + 1;
}

static int
bytes_equal(const char *a, const char *b, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (a[i] != b[i])
			return (0);
	return (1);
}

/* The reference of the ACPI matcher: every field over its full width. */
static int
ref_acpi(const struct platform_match *row, const struct platform_match *id)
{

	return (row->kind == PMK_ACPI_OEM && id->kind == PMK_ACPI_OEM &&
	    bytes_equal(row->signature, id->signature,
	    PLATFORM_SIGNATURE_SIZE) &&
	    bytes_equal(row->oem_id, id->oem_id, PLATFORM_OEM_ID_SIZE) &&
	    bytes_equal(row->oem_table_id, id->oem_table_id,
	    PLATFORM_OEM_TABLE_ID_SIZE) &&
	    row->oem_revision == id->oem_revision);
}

/* The reference of the device tree matcher: split at NULs, within len. */
static int
ref_fdt(const char *row, const char *prop, size_t len)
{
	size_t i, start, rowlen;

	rowlen = strlen(row);
	if (rowlen == 0)
		return (0);
	start = 0;
	for (i = 0; i <= len; i++) {
		if (i == len || prop[i] == '\0') {
			if (i - start == rowlen && i - start > 0 &&
			    memcmp(prop + start, row, rowlen) == 0)
				return (1);
			start = i + 1;
		}
	}
	return (0);
}

static const struct platform_quirk_entry *
registry_row(size_t i)
{
	const struct platform_quirk_entry *table;
	size_t count;

	table = platform_quirk_table(&count);
	ATF_REQUIRE(i < count);
	return (&table[i]);
}

/* Every byte of the three header fields, set to every value. */
ATF_TC_WITHOUT_HEAD(weird_acpi_every_byte_of_every_field);
ATF_TC_BODY(weird_acpi_every_byte_of_every_field, tc)
{
	const struct platform_quirk_entry *table;
	struct platform_identity id;
	size_t count, r, pos, v;

	table = platform_quirk_table(&count);
	for (r = 0; r < count; r++) {
		if (table[r].match.kind != PMK_ACPI_OEM)
			continue;
		identity_of(&table[r].match, &id);
		ATF_CHECK(platform_match_acpi_oem(&table[r].match,
		    id.match.signature, id.match.oem_id, id.match.oem_table_id,
		    id.match.oem_revision));
		for (pos = 0; pos < PLATFORM_SIGNATURE_SIZE; pos++)
			for (v = 0; v < WEIRD_BYTE_VALUES; v++) {
				identity_of(&table[r].match, &id);
				id.match.signature[pos] = (char)v;
				ATF_CHECK_MSG(platform_identity_matches(
				    &table[r].match, &id) ==
				    ref_acpi(&table[r].match, &id.match),
				    "row %zu signature byte %zu value %zu", r,
				    pos, v);
			}
		for (pos = 0; pos < PLATFORM_OEM_ID_SIZE; pos++)
			for (v = 0; v < WEIRD_BYTE_VALUES; v++) {
				identity_of(&table[r].match, &id);
				id.match.oem_id[pos] = (char)v;
				ATF_CHECK_MSG(platform_identity_matches(
				    &table[r].match, &id) ==
				    ref_acpi(&table[r].match, &id.match),
				    "row %zu oem id byte %zu value %zu", r,
				    pos, v);
			}
		for (pos = 0; pos < PLATFORM_OEM_TABLE_ID_SIZE; pos++)
			for (v = 0; v < WEIRD_BYTE_VALUES; v++) {
				identity_of(&table[r].match, &id);
				id.match.oem_table_id[pos] = (char)v;
				ATF_CHECK_MSG(platform_identity_matches(
				    &table[r].match, &id) ==
				    ref_acpi(&table[r].match, &id.match),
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
	const struct platform_quirk_entry *row;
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
	const struct platform_quirk_entry *row;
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
	struct platform_quirk_entry rows[3];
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
 * The device tree matcher against a reference: random properties made of
 * the row's own string, pieces of it and separators, with random lengths
 * that cut the property inside a string, at the end of one and past it.
 */
ATF_TC_WITHOUT_HEAD(weird_fdt_random_properties);
ATF_TC_BODY(weird_fdt_random_properties, tc)
{
	static const char *const pieces[] = { "acme,board", "acme,boar",
	    "acme,boards", "acme,", "acme", ",board", "x", "", "Acme,board",
	    "acme,board ", " acme,board", "acme;board" };
	struct platform_match m;
	char prop[PROPERTY_MAX + 1];
	size_t n, len, plen;
	u_int i, j, k, matches;

	weird_seed(2);
	memset(&m, 0, sizeof(m));
	m.kind = PMK_FDT_COMPAT;
	strlcpy(m.compatible, "acme,board", sizeof(m.compatible));
	matches = 0;
	for (i = 0; i < RANDOM_CASES; i++) {
		memset(prop, (int)weird_u32(), sizeof(prop));
		n = 0;
		k = weird_below(ALPHABET_PICK);
		for (j = 0; j < k; j++) {
			const char *p = pieces[weird_below(nitems(pieces))];

			plen = strlen(p);
			if (n + plen + 1 > sizeof(prop))
				break;
			memcpy(prop + n, p, plen);
			n += plen;
			/* Usually a NUL, sometimes not. */
			if (weird_below(ALPHABET_PICK) != 0)
				prop[n++] = '\0';
		}
		/* The length: anything from nothing to past what was built. */
		len = weird_below((uint32_t)(n + 2));
		if (len > sizeof(prop))
			len = sizeof(prop);
		if (platform_match_fdt_compat(&m, prop, len))
			matches++;
		ATF_CHECK_MSG(platform_match_fdt_compat(&m, prop, len) ==
		    ref_fdt(m.compatible, prop, len),
		    "seed 0x%jx case %u len %zu", (uintmax_t)weird_seed_used, i,
		    len);
	}
	ATF_CHECK(matches > 0);
}

/*
 * The exact length: a property that is exactly the string, with and
 * without its NUL, one byte short, and one byte longer than the string
 * with the NUL, and with the matching string only past the length that was
 * given.
 */
ATF_TC_WITHOUT_HEAD(weird_fdt_exact_length);
ATF_TC_BODY(weird_fdt_exact_length, tc)
{
	static const char prop[] = "acme,board\0acme,board";
	struct platform_match m;
	size_t slen;

	memset(&m, 0, sizeof(m));
	m.kind = PMK_FDT_COMPAT;
	strlcpy(m.compatible, "acme,board", sizeof(m.compatible));
	slen = strlen(m.compatible);
	/* One byte short of the string. */
	ATF_CHECK(!platform_match_fdt_compat(&m, prop, slen - 1));
	/* Exactly the string, without a NUL: the length ends it. */
	ATF_CHECK(platform_match_fdt_compat(&m, prop, slen));
	/* With its NUL. */
	ATF_CHECK(platform_match_fdt_compat(&m, prop, slen + 1));
	/* A leading NUL, then the string: one byte short, and whole. */
	ATF_CHECK(!platform_match_fdt_compat(&m, "\0acme,board", slen));
	ATF_CHECK(platform_match_fdt_compat(&m, "\0acme,board", slen + 1));
	/* A string one longer than the row, and one that only starts like it. */
	ATF_CHECK(!platform_match_fdt_compat(&m, "acme,boardx", slen + 1));
	ATF_CHECK(!platform_match_fdt_compat(&m, "acme,boar", slen - 1));
	/* Empty strings in a row of NULs. */
	ATF_CHECK(!platform_match_fdt_compat(&m, "\0\0\0\0", 4));
	/* A row with no string matches the empty strings of a property. */
	{
		struct platform_match empty;

		memset(&empty, 0, sizeof(empty));
		empty.kind = PMK_FDT_COMPAT;
		ATF_CHECK(!platform_match_fdt_compat(&empty, "\0\0\0\0", 4));
		ATF_CHECK(!platform_match_fdt_compat(&empty, "\0", 1));
		ATF_CHECK(!platform_match_fdt_compat(&empty, "a\0\0", 3));
	}
	ATF_CHECK(platform_match_fdt_compat(&m, "\0\0acme,board\0", slen + 3));
}

/*
 * The matcher reads the property over the length and not a byte more: the
 * property is put at the very end of a page, with no NUL, and the string
 * is looked for in every length up to the end.
 */
ATF_TC_WITHOUT_HEAD(weird_fdt_reads_only_the_length);
ATF_TC_BODY(weird_fdt_reads_only_the_length, tc)
{
	static const char text[] = "other,thing\0acme,board";
	struct platform_match m;
	struct weird_guard g;
	size_t len;

	memset(&m, 0, sizeof(m));
	m.kind = PMK_FDT_COMPAT;
	strlcpy(m.compatible, "acme,board", sizeof(m.compatible));
	for (len = 0; len <= sizeof(text) - 1; len++) {
		weird_guard_alloc(&g, len == 0 ? 1 : len);
		memcpy(g.ptr, text, len);
		ATF_CHECK_EQ(platform_match_fdt_compat(&m, g.ptr, len),
		    len == sizeof(text) - 1);
		weird_guard_free(&g);
	}
}

/*
 * The vendor part of a "compatible" string, at its limit: a string of the
 * widest size with no comma and no NUL is read to the end of the buffer and
 * not past it; a comma in the last place is the end of the vendor.
 */
ATF_TC_WITHOUT_HEAD(weird_compat_vendor_length_boundaries);
ATF_TC_BODY(weird_compat_vendor_length_boundaries, tc)
{
	struct weird_guard g;
	size_t i;

	weird_guard_alloc(&g, PLATFORM_FDT_COMPAT_SIZE);
	/* Wide, no comma, no NUL: the whole buffer, and no more. */
	memset(g.ptr, 'a', PLATFORM_FDT_COMPAT_SIZE);
	ATF_CHECK_EQ(platform_compat_vendor_len(g.ptr),
	    PLATFORM_FDT_COMPAT_SIZE);
	/* A comma at every place: the vendor is what is before it. */
	for (i = 0; i < PLATFORM_FDT_COMPAT_SIZE; i++) {
		memset(g.ptr, 'a', PLATFORM_FDT_COMPAT_SIZE);
		g.ptr[i] = ',';
		ATF_CHECK_EQ(platform_compat_vendor_len(g.ptr), i);
	}
	/* A NUL at every place. */
	for (i = 0; i < PLATFORM_FDT_COMPAT_SIZE; i++) {
		memset(g.ptr, 'a', PLATFORM_FDT_COMPAT_SIZE);
		g.ptr[i] = '\0';
		ATF_CHECK_EQ(platform_compat_vendor_len(g.ptr), i);
	}
	/* The NUL comes before the comma: the NUL ends it. */
	memset(g.ptr, 'a', PLATFORM_FDT_COMPAT_SIZE);
	g.ptr[3] = '\0';
	g.ptr[5] = ',';
	ATF_CHECK_EQ(platform_compat_vendor_len(g.ptr), 3);
	weird_guard_free(&g);
}

/*
 * The vendor of a device tree identity: the same vendor is the part before
 * the first comma of the first string, whatever the rest says; an empty
 * vendor is nobody's vendor.
 */
ATF_TC_WITHOUT_HEAD(weird_same_vendor_fdt);
ATF_TC_BODY(weird_same_vendor_fdt, tc)
{
	static const struct {
		const char	*row;
		const char	*id;
		int		same;
	} cases[] = {
		{ "acme,board", "acme,other", 1 },
		{ "acme,board", "acme,", 1 },
		{ "acme,board", "acme", 1 },
		{ "acme,board", "acmee,board", 0 },
		{ "acme,board", "acm,board", 0 },
		{ "acme,board", "Acme,board", 0 },
		{ "acme,board", ",board", 0 },
		{ ",board", ",board", 0 },
		{ ",board", "acme,board", 0 },
		{ "acme", "acme", 1 },
		{ "acme", "acme,board", 1 },
		{ "acme,board", "", 0 },
		{ "", "", 0 },
		{ "acme,board", "acme,board,extra", 1 },
	};
	struct platform_match row;
	struct platform_identity id;
	u_int i;

	for (i = 0; i < nitems(cases); i++) {
		memset(&row, 0, sizeof(row));
		row.kind = PMK_FDT_COMPAT;
		strlcpy(row.compatible, cases[i].row, sizeof(row.compatible));
		memset(&id, 0, sizeof(id));
		id.match.kind = PMK_FDT_COMPAT;
		strlcpy(id.match.compatible, cases[i].id,
		    sizeof(id.match.compatible));
		ATF_CHECK_MSG(platform_identity_same_vendor(&row, &id) ==
		    cases[i].same, "case %u: \"%s\" vs \"%s\"", i, cases[i].row,
		    cases[i].id);
	}
	/* Of another kind it is nobody's vendor, even with equal bytes. */
	id.match.kind = PMK_ACPI_OEM;
	ATF_CHECK(!platform_identity_same_vendor(&row, &id));
}

/* The SMBIOS matcher: both strings, whole, exact. */
ATF_TC_WITHOUT_HEAD(weird_smbios_strings);
ATF_TC_BODY(weird_smbios_strings, tc)
{
	static const struct {
		const char	*man;
		const char	*prod;
		int		match;
	} cases[] = {
		{ "Acme", "Board", 1 },
		{ "Acme", "board", 0 },
		{ "acme", "Board", 0 },
		{ "Acme ", "Board", 0 },
		{ "Acme", " Board", 0 },
		{ "Acme", "Board ", 0 },
		{ "Acm", "Board", 0 },
		{ "Acme", "Boar", 0 },
		{ "Acmee", "Board", 0 },
		{ "Acme", "Boardd", 0 },
		{ "", "Board", 0 },
		{ "Acme", "", 0 },
		{ "", "", 0 },
		{ "Board", "Acme", 0 },
		{ "Acme\tx", "Board", 0 },
		{ "Acme", "Board\n", 0 },
	};
	struct platform_match row, empty;
	struct weird_guard g;
	char shown[PLATFORM_SMBIOS_STRING_SIZE + 1];
	u_int i;

	memset(&row, 0, sizeof(row));
	row.kind = PMK_SMBIOS;
	strlcpy(row.smbios_manufacturer, "Acme",
	    sizeof(row.smbios_manufacturer));
	strlcpy(row.smbios_product, "Board", sizeof(row.smbios_product));
	for (i = 0; i < nitems(cases); i++)
		ATF_CHECK_MSG(platform_match_smbios(&row, cases[i].man,
		    cases[i].prod) == cases[i].match, "case %u", i);
	/* A row with empty strings matches only empty strings. */
	memset(&empty, 0, sizeof(empty));
	empty.kind = PMK_SMBIOS;
	ATF_CHECK(platform_match_smbios(&empty, "", ""));
	ATF_CHECK(!platform_match_smbios(&empty, "x", ""));
	ATF_CHECK(!platform_match_smbios(&empty, "", "x"));
	/*
	 * The strings of the widest size that fit (63 and a NUL): the string
	 * of the row is the string, and one more byte is another string.
	 */
	memset(row.smbios_manufacturer, 'm', PLATFORM_SMBIOS_STRING_SIZE - 1);
	row.smbios_manufacturer[PLATFORM_SMBIOS_STRING_SIZE - 1] = '\0';
	memset(shown, 'm', PLATFORM_SMBIOS_STRING_SIZE);
	shown[PLATFORM_SMBIOS_STRING_SIZE - 1] = '\0';
	ATF_CHECK(platform_match_smbios(&row, shown, "Board"));
	shown[PLATFORM_SMBIOS_STRING_SIZE - 1] = 'm';
	shown[PLATFORM_SMBIOS_STRING_SIZE] = '\0';
	ATF_CHECK(!platform_match_smbios(&row, shown, "Board"));
	/* The strings end at their NUL: nothing after it is read. */
	strlcpy(row.smbios_manufacturer, "Acme",
	    sizeof(row.smbios_manufacturer));
	weird_guard_alloc(&g, sizeof("Acme"));
	memcpy(g.ptr, "Acme", sizeof("Acme"));
	ATF_CHECK(platform_match_smbios(&row, g.ptr, "Board"));
	weird_guard_free(&g);
}

/*
 * The fields of an ACPI header are read over their widths and not a byte
 * more: each is put at the very end of a page followed by one that cannot
 * be read, with no terminator, in turn.
 */
ATF_TC_WITHOUT_HEAD(weird_acpi_reads_exactly_the_widths);
ATF_TC_BODY(weird_acpi_reads_exactly_the_widths, tc)
{
	const struct platform_quirk_entry *row;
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
	struct platform_quirk_result r;
	struct platform_identity id;
	const struct platform_quirk_entry *row;
	u_int i, j;
	char *b;

	weird_seed(3);
	row = registry_row(0);
	for (i = 0; i < RANDOM_CASES; i++) {
		memset(&id, 0, sizeof(id));
		b = (char *)&id;
		for (j = 0; j < sizeof(id); j++)
			b[j] = (char)weird_u32();
		id.match.kind = (enum platform_match_kind)(weird_below(
		    PMK_FDT_COMPAT + 2));
		/* Garbage is not the Altra, whatever it says it is. */
		platform_quirk_lookup(&id, &r);
		ATF_CHECK_EQ(r.matched, ref_acpi(&row->match, &id.match));
		if (!r.matched) {
			ATF_CHECK_EQ(r.flags, PQ_QUIRK_NONE);
			ATF_CHECK_EQ(r.name, NULL);
			ATF_CHECK_EQ(r.reference, NULL);
		}
		/* A near miss needs the same kind and the same OEM id. */
		ATF_CHECK_EQ(r.near_name != NULL, !r.matched &&
		    id.match.kind == PMK_ACPI_OEM &&
		    bytes_equal(id.match.oem_id, row->match.oem_id,
		    PLATFORM_OEM_ID_SIZE));
	}
}

/*
 * A table the lookup is given is the table that decides: random tables of
 * rows from a small pool (so rows repeat), against a reference that
 * unions the flags of the matching rows, takes the name and the reference
 * of the first, and names the first row of the vendor only when nothing
 * matched.  The result is filled in whatever it held before.
 */
ATF_TC_WITHOUT_HEAD(weird_random_tables);
ATF_TC_BODY(weird_random_tables, tc)
{
	static const char *const compat[POOL_SIZE] = { "acme,one",
	    "acme,two", "other,one", "other,two", "solo" };
	static const unsigned int flagpool[] = { PQ_QUIRK_NONE,
	    PQ_PCIE_ECAM_32BIT_READS, PQ_PCIE_DEVICE_MAPPINGS, PQ_ALIGN_FIXUP,
	    PQ_PCIE_ECAM_32BIT_READS | PQ_ALIGN_FIXUP };
	struct platform_quirk_entry table[MAX_ROWS];
	struct platform_quirk_result r;
	struct platform_identity id;
	unsigned int flags;
	size_t count, i, first, near;
	int matched;
	u_int c;

	weird_seed(4);
	for (c = 0; c < RANDOM_CASES; c++) {
		count = weird_below(MAX_ROWS + 1);
		memset(table, 0, sizeof(table));
		for (i = 0; i < count; i++) {
			table[i].match.kind = PMK_FDT_COMPAT;
			strlcpy(table[i].match.compatible,
			    compat[weird_below(POOL_SIZE)],
			    sizeof(table[i].match.compatible));
			table[i].name = compat[weird_below(POOL_SIZE)];
			table[i].reference = compat[weird_below(POOL_SIZE)];
			table[i].flags = flagpool[weird_below(nitems(flagpool))];
		}
		memset(&id, 0, sizeof(id));
		id.match.kind = PMK_FDT_COMPAT;
		strlcpy(id.match.compatible, compat[weird_below(POOL_SIZE)],
		    sizeof(id.match.compatible));
		id.compatible_len = strlen(id.match.compatible) + 1;
		/* The result starts as garbage. */
		memset(&r, (int)weird_u32(), sizeof(r));
		platform_quirk_lookup_in(table, count, &id, &r);

		flags = 0;
		matched = 0;
		first = near = count;
		for (i = 0; i < count; i++) {
			if (strcmp(table[i].match.compatible,
			    id.match.compatible) == 0) {
				matched = 1;
				flags |= table[i].flags;
				if (first == count)
					first = i;
			}
			if (near == count) {
				const char *a = table[i].match.compatible;
				const char *b = id.match.compatible;
				const char *ac = strchr(a, ',');
				const char *bc = strchr(b, ',');
				size_t al = ac != NULL ? (size_t)(ac - a) :
				    strlen(a);
				size_t bl = bc != NULL ? (size_t)(bc - b) :
				    strlen(b);

				if (al != 0 && al == bl && memcmp(a, b, al) == 0)
					near = i;
			}
		}
		ATF_REQUIRE_EQ(r.matched, matched);
		ATF_CHECK_EQ(r.flags, flags);
		if (matched) {
			ATF_CHECK_EQ(r.name, table[first].name);
			ATF_CHECK_EQ(r.reference, table[first].reference);
			ATF_CHECK_EQ(r.near_name, NULL);
		} else {
			ATF_CHECK_EQ(r.name, NULL);
			ATF_CHECK_EQ(r.reference, NULL);
			ATF_CHECK_EQ(r.near_name, near == count ? NULL :
			    table[near].name);
		}
	}
}

/*
 * The rows of the registry are data that must be right to be read: the
 * fields fill their width exactly (a shorter spelling would not match its
 * own platform, a longer one is cut), a row names a platform, a row asks
 * only for quirks that exist, and a row matches the identity that is built
 * from itself and nothing else.  A row added later is held to the same.
 */
ATF_TC_WITHOUT_HEAD(weird_the_rows_of_the_registry);
ATF_TC_BODY(weird_the_rows_of_the_registry, tc)
{
	const struct platform_quirk_entry *table;
	const struct platform_quirk_name *names;
	struct platform_quirk_result r;
	struct platform_identity id;
	unsigned int known;
	size_t count, nnames, i, j, k;

	table = platform_quirk_table(&count);
	names = platform_quirk_name_table(&nnames);
	ATF_REQUIRE(count > 0);
	known = 0;
	for (k = 0; k < nnames; k++)
		known |= names[k].quirk;
	for (i = 0; i < count; i++) {
		ATF_CHECK_MSG(table[i].name != NULL &&
		    table[i].name[0] != '\0', "row %zu has no name", i);
		ATF_CHECK_MSG(table[i].reference != NULL &&
		    table[i].reference[0] != '\0', "row %zu has no reference",
		    i);
		ATF_CHECK_MSG((table[i].flags & ~known) == 0,
		    "row %zu asks for a quirk that has no name", i);
		switch (table[i].match.kind) {
		case PMK_ACPI_OEM:
			ATF_CHECK_EQ(strlen(table[i].match.signature),
			    PLATFORM_SIGNATURE_SIZE);
			ATF_CHECK_EQ(strlen(table[i].match.oem_id),
			    PLATFORM_OEM_ID_SIZE);
			ATF_CHECK_EQ(strlen(table[i].match.oem_table_id),
			    PLATFORM_OEM_TABLE_ID_SIZE);
			break;
		case PMK_SMBIOS:
			ATF_CHECK(table[i].match.smbios_manufacturer[0] !=
			    '\0');
			break;
		case PMK_FDT_COMPAT:
			ATF_CHECK(table[i].match.compatible[0] != '\0');
			break;
		default:
			atf_tc_fail("row %zu has no kind", i);
		}
		/* The row matches the identity that is built from it. */
		identity_of(&table[i].match, &id);
		platform_quirk_lookup(&id, &r);
		ATF_CHECK_MSG(r.matched == 1, "row %zu is dead", i);
		ATF_CHECK_MSG((r.flags & table[i].flags) == table[i].flags,
		    "row %zu loses its flags", i);
		/* And no two rows are the same platform with another name. */
		for (j = i + 1; j < count; j++) {
			identity_of(&table[j].match, &id);
			if (!platform_identity_matches(&table[i].match, &id))
				continue;
			ATF_CHECK_MSG(strcmp(table[i].name, table[j].name) == 0,
			    "rows %zu and %zu match the same platform under "
			    "two names", i, j);
		}
	}
	/* The safety quirks are quirks, and the ECAM reads are not one. */
	ATF_CHECK((PQ_SAFETY_FLAGS & ~known) == 0);
	ATF_CHECK((PQ_SAFETY_FLAGS & PQ_PCIE_ECAM_32BIT_READS) == 0);
	ATF_CHECK(PQ_SAFETY_FLAGS != 0);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_acpi_every_byte_of_every_field);
	ATF_TP_ADD_TC(tp, weird_acpi_revision);
	ATF_TP_ADD_TC(tp, weird_acpi_padding_variants);
	ATF_TP_ADD_TC(tp, weird_only_the_fields_of_the_kind_count);
	ATF_TP_ADD_TC(tp, weird_kind_matrix);
	ATF_TP_ADD_TC(tp, weird_fdt_random_properties);
	ATF_TP_ADD_TC(tp, weird_fdt_exact_length);
	ATF_TP_ADD_TC(tp, weird_fdt_reads_only_the_length);
	ATF_TP_ADD_TC(tp, weird_compat_vendor_length_boundaries);
	ATF_TP_ADD_TC(tp, weird_same_vendor_fdt);
	ATF_TP_ADD_TC(tp, weird_smbios_strings);
	ATF_TP_ADD_TC(tp, weird_acpi_reads_exactly_the_widths);
	ATF_TP_ADD_TC(tp, weird_garbage_identities);
	ATF_TP_ADD_TC(tp, weird_random_tables);
	ATF_TP_ADD_TC(tp, weird_the_rows_of_the_registry);

	return (atf_no_error());
}
