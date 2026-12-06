/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the matchers of device tree and SMBIOS identities: random
 * properties, the exact length, what is read, the vendor part of a string.
 */

#include <sys/param.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <sys/platform_quirks.h>

#include "fixtures.h"
#include "weird_common.h"

#include "weird_matcher_common.h"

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

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_fdt_random_properties);
	ATF_TP_ADD_TC(tp, weird_fdt_exact_length);
	ATF_TP_ADD_TC(tp, weird_fdt_reads_only_the_length);
	ATF_TP_ADD_TC(tp, weird_compat_vendor_length_boundaries);
	ATF_TP_ADD_TC(tp, weird_same_vendor_fdt);
	ATF_TP_ADD_TC(tp, weird_smbios_strings);
	return (atf_no_error());
}
