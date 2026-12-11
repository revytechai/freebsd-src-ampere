/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the rows of the compatibility suite share: the context of a BAR, a view
 * of its window through one mapping, and the accesses that are made through a
 * view.  The window is an address, not a pointer: only compat_access.c turns it
 * into one, and only the accesses that store do so through a pointer that can.
 */

#ifndef _PCIEBENCH_COMPAT_INTERNAL_H_
#define	_PCIEBENCH_COMPAT_INTERNAL_H_

#include "compat.h"

enum compat_access {
	ACCESS_LOAD_ALIGNED,		/* one, two, four, eight and sixteen bytes */
	ACCESS_LOAD_UNALIGNED_8,	/* eight bytes at an odd address */
	ACCESS_LOAD_UNALIGNED_PAIR,	/* a load pair at an odd address */
	ACCESS_STORE_ALIGNED,		/* one to sixteen bytes, each read back */
	ACCESS_STORE_ONE,		/* one aligned eight-byte store */
	ACCESS_LIBC_MEMCPY_ALIGNED,	/* memcpy() of a page at offset 0 */
	ACCESS_LIBC_MEMCPY_OFFSET1,	/* memcpy() of a page and a byte at offset 1 */
	ACCESS_LIBC_MEMSET,		/* memset() of a page with zeros */
};

/* What an access did, and what memory type that says the mapping has. */
struct compat_probe {
	enum compat_outcome	outcome;
	enum compat_memtype	memtype;
};

/* The window of a BAR through one mapping. */
struct compat_view {
	void		*base;		/* the mapping, for munmap() */
	size_t		length;
	uintptr_t	win;		/* the first byte of the window */
	int		granted;	/* the attribute the kernel says it gave */
	enum map_access	access;
	int		err;		/* of the request, when base is NULL */
};

struct compat_ctx {
	int				fd;
	const struct compat_target	*t;
	struct compat_bar		*bar;
	uint64_t			span;
	uint64_t			win_off;
	bool				counter;
};

/* One request for a mapping of the window; view->base is NULL if refused. */
void	compat_map(const struct compat_ctx *c, enum map_access access,
	    int memattr, int extra_flags, void *at, struct compat_view *v);
void	compat_unmap(struct compat_view *v);
/* May a store be made through this view: allowed, and a Device attribute. */
bool	compat_may_store(const struct compat_ctx *c,
	    const struct compat_view *v);
/* May a store be tried through a mapping that cannot write: only when allowed. */
bool	compat_may_probe_store(const struct compat_ctx *c,
	    const struct compat_view *v);
/* The access, guarded; a load also says the memory type it saw. */
struct compat_probe	compat_do(const struct compat_ctx *c,
	    const struct compat_view *v, enum compat_access kind);
/*
 * The memory type an unaligned load says, from the kernel's count of the
 * accesses it served for programs: Device when the count advanced, Normal
 * when it did not, none when there is no count or it went backwards.
 */
enum compat_memtype	compat_memtype_from_counter(uint64_t before,
	    uint64_t after, bool counted);
/* The same, at an address given: the window of another mapping or a page. */
struct compat_probe	compat_do_at(const struct compat_ctx *c, uintptr_t addr,
	    enum compat_access kind);
/* Read the window as the kernel would be asked to write into it (a read(2)). */
int	compat_read_into(uintptr_t addr, size_t len);

/* The rows, in groups; each adds to c->bar. */
void	compat_rows_map(struct compat_ctx *c);
void	compat_rows_access(struct compat_ctx *c);
void	compat_rows_protect(struct compat_ctx *c);
void	compat_rows_process(struct compat_ctx *c);

/* The row id of an access through a mapping of an access kind. */
const char	*compat_access_tag(enum map_access a);

#endif	/* _PCIEBENCH_COMPAT_INTERNAL_H_ */
