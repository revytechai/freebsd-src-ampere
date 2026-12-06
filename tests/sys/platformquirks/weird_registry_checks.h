/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The checks that hold the identities and the rows of the registry to being
 * data that is right to be read.  The tests of the framework run them on the
 * made-up platform and the tests of a platform run them on the platform.
 */

#ifndef	_WEIRD_REGISTRY_CHECKS_H_
#define	_WEIRD_REGISTRY_CHECKS_H_

#include "weird_matcher_common.h"

/* The fields of an identity fill their width, as its kind needs. */
static __inline void
check_identity_fields(const struct platform_entry *e, size_t i)
{

	switch (e->match.kind) {
	case PMK_ACPI_OEM:
		ATF_CHECK_EQ(strlen(e->match.signature),
		    PLATFORM_SIGNATURE_SIZE);
		ATF_CHECK_EQ(strlen(e->match.oem_id), PLATFORM_OEM_ID_SIZE);
		ATF_CHECK_EQ(strlen(e->match.oem_table_id),
		    PLATFORM_OEM_TABLE_ID_SIZE);
		break;
	case PMK_SMBIOS:
		ATF_CHECK(e->match.smbios_manufacturer[0] != '\0');
		break;
	case PMK_FDT_COMPAT:
		ATF_CHECK(e->match.compatible[0] != '\0');
		break;
	default:
		atf_tc_fail("identity %zu has no kind", i);
	}
}

/* An identity is a platform: it has a name and matches what it builds. */
static __inline void
check_identity(const struct platform_entry *e, size_t i)
{
	struct platform_quirk_result r;
	struct platform_identity id;

	ATF_CHECK_MSG(e->name != NULL && e->name[0] != '\0',
	    "identity %zu has no name", i);
	ATF_CHECK_MSG(e->reference == NULL || e->reference[0] != '\0',
	    "identity %zu has an empty reference", i);
	ATF_CHECK_MSG(e->reference == NULL || strstr(e->reference,
	    PLATFORM_REFERENCE_SEPARATOR) == NULL,
	    "identity %zu has a reference with the separator in it", i);
	check_identity_fields(e, i);
	identity_of(&e->match, &id);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_MSG(r.matched == 1, "identity %zu is dead", i);
}

/* No two identities are the same platform by two names. */
static __inline void
check_names_are_one(const struct platform_entry *const *ids, size_t nids)
{
	struct platform_identity id;
	size_t i, j;

	for (i = 0; i < nids; i++) {
		for (j = i + 1; j < nids; j++) {
			identity_of(&ids[j]->match, &id);
			if (!platform_identity_matches(&ids[i]->match, &id))
				continue;
			ATF_CHECK_MSG(strcmp(ids[i]->name, ids[j]->name) == 0,
			    "identities %zu and %zu match the same platform "
			    "under two names", i, j);
		}
	}
}

/* The quirks that have a name. */
static __inline unsigned int
known_quirks(void)
{
	const struct platform_quirk_name *names;
	unsigned int known;
	size_t nnames, k;

	names = platform_quirk_name_table(&nnames);
	known = 0;
	for (k = 0; k < nnames; k++)
		known |= names[k].quirk;
	return (known);
}

/* A row is for a platform that is registered, and says what it asks and why. */
static __inline void
check_row(const struct platform_quirk_entry *row, size_t i,
    const struct platform_entry *const *ids, size_t nids)
{
	struct platform_quirk_result r;
	struct platform_identity id;
	size_t j;
	int registered;

	ATF_REQUIRE_MSG(row->platform != NULL, "row %zu is for no platform", i);
	registered = 0;
	for (j = 0; j < nids; j++)
		if (ids[j] == row->platform)
			registered = 1;
	ATF_CHECK_MSG(registered, "row %zu is for a platform that is not "
	    "registered", i);
	ATF_CHECK_MSG(row->reference != NULL && row->reference[0] != '\0',
	    "row %zu has no reference", i);
	ATF_CHECK_MSG(strstr(row->reference, PLATFORM_REFERENCE_SEPARATOR) ==
	    NULL, "row %zu has a reference with the separator in it", i);
	ATF_CHECK_MSG((row->flags & ~known_quirks()) == 0,
	    "row %zu asks for a quirk that has no name", i);
	/* The row is in effect for the identity of its platform. */
	identity_of(&row->platform->match, &id);
	platform_quirk_lookup(&id, &r);
	ATF_CHECK_MSG((r.flags & row->flags) == row->flags,
	    "row %zu loses its flags", i);
}

/*
 * The identities and the rows of the registry are data that must be right
 * to be read: the fields fill their width exactly (a shorter spelling
 * would not match its own platform, a longer one is cut), an identity names
 * a platform, a row is for a platform that is registered, asks only for
 * quirks that exist and says why, and an identity matches the identity
 * that is built from itself and nothing else.  Whatever is added later is
 * held to the same.
 */
static __inline void
check_registry(void)
{
	const struct platform_entry *const *ids;
	const struct platform_quirk_entry *const *rows;
	size_t nids, nrows, i;

	ids = SET_BEGIN(platform_entry_set);
	nids = SET_COUNT(platform_entry_set);
	rows = SET_BEGIN(platform_quirk_entry_set);
	nrows = SET_COUNT(platform_quirk_entry_set);
	ATF_REQUIRE(nids > 0);
	for (i = 0; i < nids; i++)
		check_identity(ids[i], i);
	check_names_are_one(ids, nids);
	for (i = 0; i < nrows; i++)
		check_row(rows[i], i, ids, nids);
	/* The safety quirks are quirks, and the ECAM reads are not one. */
	ATF_CHECK((PQ_SAFETY_FLAGS & ~known_quirks()) == 0);
	ATF_CHECK((PQ_SAFETY_FLAGS & PQ_PCIE_ECAM_32BIT_READS) == 0);
	ATF_CHECK(PQ_SAFETY_FLAGS != 0);
}

#endif	/* _WEIRD_REGISTRY_CHECKS_H_ */
