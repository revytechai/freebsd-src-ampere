/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the lookup in the registry: random identities and rows
 * against a reference, and the identities and the rows that are registered.
 */

#include <sys/param.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <sys/platform_quirks.h>

#include "fixtures.h"
#include "weird_common.h"

#include "weird_registry_checks.h"

static void
expected_references(const char **list, size_t *count, const char *reference)
{
	size_t i, n;

	if (reference == NULL)
		return;
	for (i = 0; i < *count; i++)
		if (strcmp(list[i], reference) == 0)
			return;
	/* Kept in the order of the text. */
	n = *count;
	list[n] = reference;
	while (n > 0 && strcmp(list[n - 1], list[n]) > 0) {
		reference = list[n - 1];
		list[n - 1] = list[n];
		list[n] = reference;
		n--;
	}
	(*count)++;
}

/* A random registry: identities and rows made of a small pool. */
struct random_registry {
	struct platform_entry		ids[MAX_ROWS];
	const struct platform_entry	*idp[MAX_ROWS];
	struct platform_quirk_entry	rows[MAX_ROWS];
	const struct platform_quirk_entry *rowp[MAX_ROWS];
	size_t				nids;
	size_t				nrows;
};

static const char *const pool_compat[POOL_SIZE] = { "acme,one", "acme,two",
    "other,one", "other,two", "solo" };
static const char *const pool_refs[] = { NULL, "ref a", "ref b", "ref c" };

static void
random_registry(struct random_registry *g)
{
	static const unsigned int flagpool[] = { PQ_QUIRK_NONE,
	    PQ_PCIE_ECAM_32BIT_READS, PQ_PCIE_DEVICE_MAPPINGS, PQ_ALIGN_FIXUP,
	    PQ_PCIE_ECAM_32BIT_READS | PQ_ALIGN_FIXUP };
	size_t i;

	memset(g, 0, sizeof(*g));
	g->nids = weird_below(MAX_ROWS + 1);
	g->nrows = g->nids == 0 ? 0 : weird_below(MAX_ROWS + 1);
	for (i = 0; i < g->nids; i++) {
		g->ids[i].match.kind = PMK_FDT_COMPAT;
		strlcpy(g->ids[i].match.compatible,
		    pool_compat[weird_below(POOL_SIZE)],
		    sizeof(g->ids[i].match.compatible));
		g->ids[i].name = pool_compat[weird_below(POOL_SIZE)];
		g->ids[i].reference = pool_refs[weird_below(nitems(pool_refs))];
		g->idp[i] = &g->ids[i];
	}
	for (i = 0; i < g->nrows; i++) {
		g->rows[i].platform = &g->ids[weird_below(g->nids)];
		g->rows[i].reference =
		    pool_refs[weird_below(nitems(pool_refs))];
		g->rows[i].flags = flagpool[weird_below(nitems(flagpool))];
		g->rowp[i] = &g->rows[i];
	}
}

/* Does the vendor part of two "compatible" strings agree? */
static int
same_vendor_part(const char *a, const char *b)
{
	const char *ac = strchr(a, ',');
	const char *bc = strchr(b, ',');
	size_t al = ac != NULL ? (size_t)(ac - a) : strlen(a);
	size_t bl = bc != NULL ? (size_t)(bc - b) : strlen(b);

	return (al != 0 && al == bl && memcmp(a, b, al) == 0);
}

/* What the lookup must say: the reference, written out the plain way. */
struct expected {
	int		matched;
	unsigned int	flags;
	size_t		first;		/* the first identity that matches */
	size_t		near;		/* the first identity of the vendor */
	size_t		nlist;
	char		text[PLATFORM_REFERENCE_SIZE];
};

static void
expect_of(const struct random_registry *g, const struct platform_identity *id,
    struct expected *x)
{
	const char *list[MAX_ROWS + 1];
	size_t i;

	memset(x, 0, sizeof(*x));
	x->first = x->near = g->nids;
	for (i = 0; i < g->nids; i++) {
		if (strcmp(g->ids[i].match.compatible,
		    id->match.compatible) == 0 && x->first == g->nids) {
			x->matched = 1;
			x->first = i;
			expected_references(list, &x->nlist,
			    g->ids[i].reference);
		}
		if (x->near == g->nids && same_vendor_part(
		    g->ids[i].match.compatible, id->match.compatible))
			x->near = i;
	}
	for (i = 0; i < g->nrows; i++) {
		if (strcmp(g->rows[i].platform->match.compatible,
		    id->match.compatible) != 0)
			continue;
		x->flags |= g->rows[i].flags;
		expected_references(list, &x->nlist, g->rows[i].reference);
	}
	for (i = 0; i < x->nlist; i++) {
		if (i > 0)
			strlcat(x->text, "; ", sizeof(x->text));
		strlcat(x->text, list[i], sizeof(x->text));
	}
}

static void
check_lookup(const struct random_registry *g, const struct expected *x,
    const struct platform_quirk_result *r)
{

	ATF_REQUIRE_EQ(r->matched, x->matched);
	ATF_CHECK_EQ(r->flags, x->flags);
	if (!x->matched) {
		ATF_CHECK_EQ(r->name, NULL);
		ATF_CHECK_EQ(r->reference, NULL);
		ATF_CHECK_EQ(r->near_name, x->near == g->nids ? NULL :
		    g->ids[x->near].name);
		return;
	}
	ATF_CHECK_EQ(r->name, g->ids[x->first].name);
	if (x->nlist == 0)
		ATF_CHECK_EQ(r->reference, NULL);
	else
		ATF_CHECK_STREQ(r->reference, x->text);
	ATF_CHECK_EQ(r->near_name, NULL);
}

/*
 * The identities and the rows the lookup is given are the registry that
 * decides: random identities and rows from a small pool (so they repeat),
 * against a reference that unions the flags of the rows whose platform
 * matches, takes the name of the first identity that matches, gives the
 * references of that identity and of those rows once each, in the order of
 * their text, and names the first identity of the vendor only when nothing
 * matched.  The result is filled in whatever it held before.
 */
ATF_TC_WITHOUT_HEAD(weird_random_tables);
ATF_TC_BODY(weird_random_tables, tc)
{
	struct random_registry g;
	struct platform_quirk_result r;
	struct platform_identity id;
	struct expected x;
	u_int c;

	weird_seed(4);
	for (c = 0; c < RANDOM_CASES; c++) {
		random_registry(&g);
		memset(&id, 0, sizeof(id));
		id.match.kind = PMK_FDT_COMPAT;
		strlcpy(id.match.compatible, pool_compat[weird_below(POOL_SIZE)],
		    sizeof(id.match.compatible));
		id.compatible_len = strlen(id.match.compatible) + 1;
		/* The result starts as garbage. */
		memset(&r, (int)weird_u32(), sizeof(r));
		platform_quirk_lookup_in(g.idp, g.nids, g.rowp, g.nrows, &id,
		    &r);
		expect_of(&g, &id, &x);
		check_lookup(&g, &x, &r);
	}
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
ATF_TC_WITHOUT_HEAD(weird_the_rows_of_the_registry);
ATF_TC_BODY(weird_the_rows_of_the_registry, tc)
{

	check_registry();
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_random_tables);
	ATF_TP_ADD_TC(tp, weird_the_rows_of_the_registry);
	return (atf_no_error());
}
