/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The registry: the identities of the platforms and the rows of quirks,
 * and the lookup in them.
 *
 * A platform registers itself, in two linker sets, from files of its own
 * (see the directory of the platform): its identity (PLATFORM_ENTRY(): how
 * the platform is recognised and what it is called) and, for each fix that
 * the platform needs, a row (PLATFORM_QUIRK_ENTRY(): which identity it is
 * for, the quirk bits and the reference that says so).  Nothing in the
 * framework names a platform, and a platform is added by adding its files
 * and one line to the list of kernel files.
 *
 * The lookup matches the identity of the machine against the identities,
 * gives the union of the flags of the rows whose platform matched, and the
 * references of the identity and of those rows, each once, in the order of
 * their text, which does not depend on the order in which the files were
 * linked.
 */

#ifndef	_DEV_PLATFORM_QUIRKS_PQ_REGISTRY_H_
#define	_DEV_PLATFORM_QUIRKS_PQ_REGISTRY_H_

#include <sys/linker_set.h>

#include <dev/platform_quirks/pq_bits.h>
#include <dev/platform_quirks/pq_match.h>

/*
 * The device windows of a platform: the ranges of physical addresses where
 * its PCIe devices are, [start, end).  The forced device mappings are for
 * these ranges only, and a range that overlaps RAM is never in a window,
 * see lkpi_pcie_mappings_in_ram().  The windows belong to the row of the
 * platform: a correction on another system is one more row, with its own
 * windows, and no change to the fix.
 *
 * A platform whose windows are not known (it could not be told apart, or
 * its row carries none) has no windows, and every range that is not RAM
 * is taken for one: the safe answer, because a mapping that is forced
 * where it need not be costs speed, and one that is not forced where it
 * must be corrupts a write.
 */
struct platform_window {
	uint64_t	start;		/* the first address of the window */
	uint64_t	end;		/* the first address after it */
};

/*
 * The identity of a platform: how it is recognised, what it is called, and
 * optionally the reference that says why it needs quirks, which the boot
 * line gives even when no fix for it is in the kernel.
 */
struct platform_entry {
	struct platform_match	match;
	const char		*name;
	const char		*reference;	/* or NULL */
};

/*
 * One row of quirks: the platform it is for (an identity that is
 * registered), the quirks, and the reference that says so.  A platform has
 * one row for each fix, so that two fixes for one platform touch no common
 * line.
 */
struct platform_quirk_entry {
	const struct platform_entry	*platform;
	unsigned int			flags;
	const char			*reference;	/* or NULL */
	/* The device windows of the platform: NULL when not known. */
	const struct platform_window	*windows;
	size_t				nwindows;
};

SET_DECLARE(platform_entry_set, const struct platform_entry);
SET_DECLARE(platform_quirk_entry_set, const struct platform_quirk_entry);

#define	PLATFORM_ENTRY(entry)		DATA_SET(platform_entry_set, entry)
#define	PLATFORM_QUIRK_ENTRY(row)	DATA_SET(platform_quirk_entry_set, row)

/*
 * The references that a platform gives are those of its identity and of
 * the rows that match, each once, joined with PLATFORM_REFERENCE_SEPARATOR
 * (which a reference does not contain, so that the text tells how many
 * there are).
 * The room for their text is PLATFORM_REFERENCE_SIZE; a text that does not
 * fit is cut at the end, so what is kept does not depend on the order of
 * the rows either.
 */
#define	PLATFORM_REFERENCE_SIZE		256
#define	PLATFORM_REFERENCE_SEPARATOR	"; "

/*
 * What the registry found for a platform: the quirks in effect, the name
 * of the platform and the references.
 */
struct platform_quirk_result {
	unsigned int	flags;		/* the quirks in effect */
	int		matched;	/* 1 when a platform matched */
	const char	*name;		/* the name of the platform, or NULL */
	const char	*reference;	/* the references, or NULL */
	/* A platform of the same vendor that did not match, or NULL. */
	const char	*near_name;
	/* The text that "reference" points to. */
	char		reference_text[PLATFORM_REFERENCE_SIZE];
	/*
	 * The device windows of the first matching row that has any, or
	 * NULL: then every range that is not RAM is taken for one.
	 */
	const struct platform_window	*windows;
	size_t		nwindows;
};

/*
 * The reference that comes next in the order of the text: the smallest of
 * the references of the identity and of the rows whose platform matches
 * that is greater than "last" (or the smallest of all, when "last" is
 * NULL), or NULL when there is none.  Taking them one by one in the order
 * of their text lists each once, in the same order whatever the order of
 * the rows, and needs no room for a list.
 */
static __inline const char *
platform_reference_after(const struct platform_entry *platform,
    const struct platform_quirk_entry *const *rows, size_t nrows,
    const struct platform_identity *id, const char *last)
{
	const char *best, *candidate;
	size_t i;

	best = NULL;
	for (i = 0; i <= nrows; i++) {
		if (i == 0) {
			candidate = platform != NULL ? platform->reference : NULL;
		} else {
			candidate = NULL;
			if (rows[i - 1]->platform != NULL &&
			    platform_identity_matches(
			    &rows[i - 1]->platform->match, id))
				candidate = rows[i - 1]->reference;
		}
		if (candidate == NULL || candidate[0] == '\0')
			continue;
		if (last != NULL && strcmp(candidate, last) <= 0)
			continue;
		if (best == NULL || strcmp(candidate, best) < 0)
			best = candidate;
	}
	return (best);
}

/*
 * The quirks of the platform the identity describes, in the identities and
 * the rows given.  The name is that of the first identity that matches,
 * and the references are those of that identity and of the rows whose
 * platform matches, each once, in the order of their text.  A platform
 * that matches nothing has no quirk, and the name of the first identity of
 * the same vendor, if there is one, so that a near miss can be told.
 */
static __inline void
platform_quirk_lookup_in(const struct platform_entry *const *ids, size_t nids,
    const struct platform_quirk_entry *const *rows, size_t nrows,
    const struct platform_identity *id, struct platform_quirk_result *result)
{
	const struct platform_entry *platform;
	const char *reference;
	size_t i;

	result->flags = PQ_QUIRK_NONE;
	result->matched = 0;
	result->name = NULL;
	result->reference = NULL;
	result->near_name = NULL;
	result->reference_text[0] = '\0';
	result->windows = NULL;
	result->nwindows = 0;
	platform = NULL;
	for (i = 0; i < nids; i++) {
		if (!platform_identity_matches(&ids[i]->match, id))
			continue;
		platform = ids[i];
		result->matched = 1;
		result->name = platform->name;
		break;
	}
	for (i = 0; i < nrows; i++) {
		if (rows[i]->platform == NULL ||
		    !platform_identity_matches(&rows[i]->platform->match, id))
			continue;
		if (result->windows == NULL && rows[i]->windows != NULL &&
		    rows[i]->nwindows != 0) {
			result->windows = rows[i]->windows;
			result->nwindows = rows[i]->nwindows;
		}
		if (!result->matched) {
			result->matched = 1;
			result->name = rows[i]->platform->name;
		}
		result->flags |= rows[i]->flags;
	}
	if (result->matched) {
		reference = NULL;
		while ((reference = platform_reference_after(platform, rows,
		    nrows, id, reference)) != NULL) {
			if (result->reference_text[0] != '\0')
				strlcat(result->reference_text,
				    PLATFORM_REFERENCE_SEPARATOR,
				    sizeof(result->reference_text));
			strlcat(result->reference_text, reference,
			    sizeof(result->reference_text));
		}
		if (result->reference_text[0] != '\0')
			result->reference = result->reference_text;
		return;
	}
	for (i = 0; i < nids; i++) {
		if (platform_identity_same_vendor(&ids[i]->match, id)) {
			result->near_name = ids[i]->name;
			return;
		}
	}
}

/*
 * The quirks of the platform the identity describes, in the registry: the
 * identities and the rows that the linker collected.
 */
static __inline void
platform_quirk_lookup(const struct platform_identity *id,
    struct platform_quirk_result *result)
{

	platform_quirk_lookup_in(SET_BEGIN(platform_entry_set),
	    SET_COUNT(platform_entry_set), SET_BEGIN(platform_quirk_entry_set),
	    SET_COUNT(platform_quirk_entry_set), id, result);
}

#endif	/* _DEV_PLATFORM_QUIRKS_PQ_REGISTRY_H_ */
