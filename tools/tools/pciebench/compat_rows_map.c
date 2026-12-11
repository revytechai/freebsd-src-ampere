/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The rows of the request: does the kernel give a mapping, with what errno, and
 * what attribute does it say it gave.  Every combination of read-only and
 * read-write with the flags a program may pass.
 */

#include <sys/mman.h>
#include <sys/types.h>
#include <sys/pciio.h>
#include <sys/param.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "compat_internal.h"

const char *
compat_access_tag(enum map_access a)
{

	return (a == MAP_ACCESS_READ_WRITE ? "rw" : "ro");
}

static const struct {
	const char	*tag;
	int		flags;
} map_flags[] = {
	{ "plain", 0 },
	{ "excl", PCIIO_BAR_MMAP_EXCL },
	{ "fixed", PCIIO_BAR_MMAP_FIXED },
	{ "fixed_excl", PCIIO_BAR_MMAP_FIXED | PCIIO_BAR_MMAP_EXCL },
};

/* The row of one request: ok, or the errno the kernel gave. */
static void
map_row(struct compat_ctx *c, enum map_access access, size_t f, size_t length)
{
	struct compat_view v;
	void *at = NULL;
	char id[COMPAT_ID_MAX];
	bool fixed = (map_flags[f].flags & PCIIO_BAR_MMAP_FIXED) != 0;

	/* A fixed request names an address: a reserved range of the size. */
	if (fixed) {
		at = mmap(NULL, length, PROT_NONE, MAP_GUARD, -1, 0);
		if (at == MAP_FAILED)
			at = NULL;
	}
	compat_map(c, access, VM_MEMATTR_WRITE_COMBINING, map_flags[f].flags,
	    at, &v);
	snprintf(id, sizeof(id), "map.%s.%s", compat_access_tag(access),
	    map_flags[f].tag);
	if (v.base != NULL)
		compat_add(c->bar, id, COMPAT_OK, 0, COMPAT_CLASS_SAME,
		    COMPAT_MEMTYPE_NONE, NULL);
	else
		compat_add(c->bar, id, COMPAT_ERRNO, v.err, COMPAT_CLASS_SAME,
		    COMPAT_MEMTYPE_NONE, NULL);
	compat_unmap(&v);
	if (at != NULL && v.err != 0)
		munmap(at, length);
}

static void
granted_rows(struct compat_ctx *c)
{
	static const struct {
		const char	*tag;
		int		attr;
	} asked[] = {
		{ "wc", VM_MEMATTR_WRITE_COMBINING },
		{ "uc", VM_MEMATTR_UNCACHEABLE },
	};
	char id[COMPAT_ID_MAX];
	struct compat_view v;

	for (int a = 0; a < MAP_ACCESS_COUNT; a++) {
		for (size_t k = 0; k < nitems(asked); k++) {
			compat_map(c, (enum map_access)a, asked[k].attr, 0, NULL,
			    &v);
			snprintf(id, sizeof(id), "granted.%s.%s",
			    compat_access_tag((enum map_access)a), asked[k].tag);
			if (v.base == NULL) {
				compat_add(c->bar, id, COMPAT_ERRNO, v.err,
				    COMPAT_CLASS_GRANTED_WORD,
				    COMPAT_MEMTYPE_NONE, NULL);
				continue;
			}
			compat_add(c->bar, id, COMPAT_OK, 0,
			    COMPAT_CLASS_GRANTED_WORD, COMPAT_MEMTYPE_NONE,
			    NULL);
			compat_word_last(c->bar, memattr_name(v.granted));
			compat_unmap(&v);
		}
	}
}

void
compat_rows_map(struct compat_ctx *c)
{
	struct compat_view v;
	size_t length;

	/* The size of one mapping, from a plain request, for the fixed ones. */
	compat_map(c, MAP_ACCESS_READ_ONLY, VM_MEMATTR_WRITE_COMBINING, 0, NULL,
	    &v);
	length = v.base != NULL ? v.length : (size_t)c->t->length;
	compat_unmap(&v);
	for (int a = 0; a < MAP_ACCESS_COUNT; a++)
		for (size_t f = 0; f < nitems(map_flags); f++)
			map_row(c, (enum map_access)a, f, length);
	granted_rows(c);
}
