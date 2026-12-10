/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The BARs that the kernel module holds kept across runs, so that a program
 * that maps them in between (the tool, in a run of its own) gets the
 * attributes it asks for.  A table of ranges: add one, remove one, ask.  The
 * module and its test use the same code.
 */

#ifndef _PCIEBENCH_HOLDTAB_H_
#define	_PCIEBENCH_HOLDTAB_H_

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#endif

/* The most BARs held at once. */
#define	HOLD_TABLE_MAX		8

struct hold_entry {
	uint64_t	pa;
	uint64_t	len;
	bool		used;
};

enum hold_result {
	HOLD_ADDED,		/* a new entry */
	HOLD_PRESENT,		/* the range was held already */
	HOLD_FULL,		/* no room for another */
	HOLD_REMOVED,
	HOLD_ABSENT,		/* the range was not held */
};

static inline bool
hold_has(const struct hold_entry *table, size_t n, uint64_t pa, uint64_t len)
{

	for (size_t i = 0; i < n; i++)
		if (table[i].used && table[i].pa == pa && table[i].len == len)
			return (true);
	return (false);
}

static inline enum hold_result
hold_add(struct hold_entry *table, size_t n, uint64_t pa, uint64_t len)
{
	struct hold_entry *room = NULL;

	if (hold_has(table, n, pa, len))
		return (HOLD_PRESENT);
	for (size_t i = 0; i < n && room == NULL; i++)
		if (!table[i].used)
			room = &table[i];
	if (room == NULL)
		return (HOLD_FULL);
	*room = (struct hold_entry){ .pa = pa, .len = len, .used = true };
	return (HOLD_ADDED);
}

static inline enum hold_result
hold_remove(struct hold_entry *table, size_t n, uint64_t pa, uint64_t len)
{

	for (size_t i = 0; i < n; i++) {
		if (table[i].used && table[i].pa == pa && table[i].len == len) {
			table[i].used = false;
			return (HOLD_REMOVED);
		}
	}
	return (HOLD_ABSENT);
}

#endif	/* _PCIEBENCH_HOLDTAB_H_ */
