/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The rows of the accesses: aligned loads, an unaligned load and an unaligned
 * load pair, through a mapping that cannot write and one that can; aligned
 * stores with a readback, a store through a mapping that cannot write, and the
 * three copies of the C library through one that can.  An unaligned access is
 * how a program learns the memory type of its mapping: served is Normal, refused
 * is Device.
 */

#include <sys/types.h>
#include <sys/param.h>

#include <stdio.h>

#include "compat_internal.h"

#define	NOT_RUN_DETAIL	"stores are made only into a BAR that --allow-write " \
			"names, through a mapping the kernel gave a Device " \
			"attribute"

/* The class of an unaligned access: a mapping that can write differs for now. */
static enum compat_class
unaligned_class(enum map_access a)
{

	return (a == MAP_ACCESS_READ_WRITE ? COMPAT_CLASS_UNTIL_EL0_FIXUP :
	    COMPAT_CLASS_SAME);
}

static void
row_probe(struct compat_ctx *c, const char *kind, enum map_access a,
    struct compat_probe p, enum compat_class cls)
{
	char id[COMPAT_ID_MAX];

	snprintf(id, sizeof(id), "%s.%s", kind, compat_access_tag(a));
	compat_add(c->bar, id, p.outcome, 0, cls, p.memtype, NULL);
}

static void
not_run(struct compat_ctx *c, const char *id, enum compat_class cls)
{

	compat_add(c->bar, id, COMPAT_NOT_RUN, 0, cls, COMPAT_MEMTYPE_NONE,
	    NOT_RUN_DETAIL);
}

/* The loads through one mapping. */
static void
load_rows(struct compat_ctx *c, enum map_access a)
{
	struct compat_view v;

	compat_map(c, a, VM_MEMATTR_WRITE_COMBINING, 0, NULL, &v);
	if (v.base == NULL)
		return;
	row_probe(c, "load.aligned", a, compat_do(c, &v, ACCESS_LOAD_ALIGNED),
	    COMPAT_CLASS_SAME);
	row_probe(c, "load.unaligned8", a,
	    compat_do(c, &v, ACCESS_LOAD_UNALIGNED_8), unaligned_class(a));
	row_probe(c, "load.unaligned_pair", a,
	    compat_do(c, &v, ACCESS_LOAD_UNALIGNED_PAIR), unaligned_class(a));
	compat_unmap(&v);
}

/* A store through a mapping that cannot write is refused, and writes nothing. */
static void
store_readonly_row(struct compat_ctx *c)
{
	struct compat_view v;

	compat_map(c, MAP_ACCESS_READ_ONLY, VM_MEMATTR_WRITE_COMBINING, 0,
	    NULL, &v);
	if (v.base == NULL)
		return;
	if (compat_may_probe_store(c, &v))
		compat_add(c->bar, "store.one.ro",
		    compat_do(c, &v, ACCESS_STORE_ONE).outcome, 0,
		    COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
	else
		not_run(c, "store.one.ro", COMPAT_CLASS_SAME);
	compat_unmap(&v);
}

static void
libc_row(struct compat_ctx *c, const struct compat_view *v, const char *id,
    enum compat_access kind, enum compat_class cls)
{

	if (compat_may_store(c, v))
		compat_add(c->bar, id, compat_do(c, v, kind).outcome, 0, cls,
		    COMPAT_MEMTYPE_NONE, NULL);
	else
		not_run(c, id, cls);
}

/* The stores, and the copies of the C library, through a mapping that can write. */
static void
store_rows(struct compat_ctx *c)
{
	struct compat_view v;

	compat_map(c, MAP_ACCESS_READ_WRITE, VM_MEMATTR_WRITE_COMBINING, 0,
	    NULL, &v);
	if (v.base == NULL)
		return;
	if (compat_may_store(c, &v))
		compat_add(c->bar, "store.aligned.rw",
		    compat_do(c, &v, ACCESS_STORE_ALIGNED).outcome, 0,
		    COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
	else
		not_run(c, "store.aligned.rw", COMPAT_CLASS_SAME);
	libc_row(c, &v, "libc.memcpy_aligned.rw", ACCESS_LIBC_MEMCPY_ALIGNED,
	    COMPAT_CLASS_SAME);
	libc_row(c, &v, "libc.memcpy_offset1.rw", ACCESS_LIBC_MEMCPY_OFFSET1,
	    COMPAT_CLASS_UNTIL_EL0_FIXUP);
	libc_row(c, &v, "libc.memset.rw", ACCESS_LIBC_MEMSET,
	    COMPAT_CLASS_UNTIL_EL0_FIXUP);
	compat_unmap(&v);
}

void
compat_rows_access(struct compat_ctx *c)
{

	for (int a = 0; a < MAP_ACCESS_COUNT; a++)
		load_rows(c, (enum map_access)a);
	store_readonly_row(c);
	store_rows(c);
}
