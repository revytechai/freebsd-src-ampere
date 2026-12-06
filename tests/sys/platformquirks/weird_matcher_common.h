/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the weird tests of the matcher share: an identity built from a row,
 * the reference matchers, and the identities of the registry.
 */

#ifndef	_WEIRD_MATCHER_COMMON_H_
#define	_WEIRD_MATCHER_COMMON_H_

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <sys/platform_quirks.h>

#include "fixtures.h"
#include "weird_common.h"

#define	REVISION_BITS	32
#define	PROPERTY_MAX	(PLATFORM_FDT_COMPAT_SIZE - 1)
#define	POOL_SIZE	5
#define	MAX_ROWS	6
/* A "compatible" string that is long enough for the property to be long. */
#define	LONG_STRING	96
#define	FIELD_PROBES	4
#define	ALPHABET_PICK	8

/* An identity that is the one of a row, field for field. */
static __inline void
identity_of(const struct platform_match *row, struct platform_identity *id)
{

	memset(id, 0, sizeof(*id));
	id->match = *row;
	id->compatible_len = strlen(row->compatible) + 1;
}

static __inline int
bytes_equal(const char *a, const char *b, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (a[i] != b[i])
			return (0);
	return (1);
}

/* The reference of the ACPI matcher: every field over its full width. */
static __inline int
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
static __inline int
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

/* The i-th identity of the registry that is recognised by ACPI tables. */
static const struct platform_entry *
registry_row(size_t i)
{
	const struct platform_entry *const *table;
	size_t count, n;

	table = SET_BEGIN(platform_entry_set);
	count = SET_COUNT(platform_entry_set);
	for (n = 0; n < count; n++) {
		if (table[n]->match.kind != PMK_ACPI_OEM)
			continue;
		if (i-- == 0)
			return (table[n]);
	}
	atf_tc_fail("the registry has no such identity");
	return (NULL);
}
/* Random garbage identities against the registry: never a match. */
static __inline void
check_garbage_identities(void)
{
	struct platform_quirk_result r;
	struct platform_identity id;
	const struct platform_entry *row;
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
		/* The length of the property is a length of the property. */
		id.compatible_len = weird_below(PLATFORM_FDT_COMPAT_SIZE + 1);
		/* Garbage is not the made-up platform, whatever it says it is. */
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

#endif	/* _WEIRD_MATCHER_COMMON_H_ */
