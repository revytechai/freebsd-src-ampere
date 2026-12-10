/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Which window of a BAR each attribute reads, for the tool and the kernel
 * module alike.  A device may answer the first read of a window more slowly
 * than the second, so the windows are taken in turn, one for each attribute of
 * each run, and a first pass is cold while the window it reads is one that no
 * earlier pass touched.  Once the turn has gone round (or when it is not known)
 * a window is read again and its first pass is not cold; bar_window_fresh says
 * which.  The attributes are not told apart by which of them came first.
 */

#ifndef _PCIEBENCH_WINDOW_H_
#define	_PCIEBENCH_WINDOW_H_

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#endif

/*
 * The number of the window attribute attr reads in run run, of nwin windows
 * (the turn starts over after the last); no window at all is window 0.
 */
static inline uint64_t
bar_window_index(uint64_t run, size_t attr, size_t nattrs, uint64_t nwin)
{

	if (nwin == 0)
		return (0);
	return ((run * nattrs + attr) % nwin);
}

/*
 * Is the window of this attribute in this run one that no earlier run or
 * attribute has read: the windows are taken in turn, and none is left once
 * runs times attributes have used them all.
 */
static inline bool
bar_window_fresh(uint64_t run, size_t attr, size_t nattrs, uint64_t nwin)
{

	return (run * nattrs + attr < nwin);
}

/*
 * The size of a window: the span asked for, and no more than the BAR can give
 * every attribute a window of its own, in whole units of unit bytes.  0 when
 * the BAR cannot give each of them one unit.
 */
static inline uint64_t
bar_window_size(uint64_t span, uint64_t barlen, size_t nattrs, uint64_t unit)
{
	uint64_t room = barlen / nattrs / unit * unit;

	return (span < room ? span / unit * unit : room);
}

/*
 * The runs that a module has made on each BAR it was asked about, so that the
 * windows are taken in turn per BAR and not over all of them.  key is the
 * physical address of the BAR.
 */
#define	WINDOW_CURSORS_MAX	8

struct window_cursor {
	uint64_t	key;
	uint64_t	size;		/* of the windows that were read */
	uint64_t	runs;
	bool		used;
	bool		unknown;	/* windows of another size were read */
};

/*
 * The turn of the BAR with this key, for windows of this size: *prior is the
 * number of runs that read their windows before it.  Looking does not count a
 * run.  false when the turn is not known, and the windows are not to be taken
 * as fresh: the table has no room for this BAR, or windows of another size were
 * read on it, which cover bytes that these may cover too.
 */
static inline bool
window_cursor_peek(const struct window_cursor *table, size_t n, uint64_t key,
    uint64_t size, uint64_t *prior)
{
	bool room = false;

	*prior = 0;
	for (size_t i = 0; i < n; i++) {
		if (table[i].used && table[i].key == key) {
			*prior = table[i].runs;
			return (!table[i].unknown && table[i].size == size);
		}
		room |= !table[i].used;
	}
	return (room);
}

/*
 * A run read its windows of this size on the BAR: count it.  A BAR that has
 * no room in the table is not counted; one that was read with windows of
 * another size is not known from then on.
 */
static inline void
window_cursor_done(struct window_cursor *table, size_t n, uint64_t key,
    uint64_t size)
{
	struct window_cursor *free_slot = NULL;

	for (size_t i = 0; i < n; i++) {
		if (table[i].used && table[i].key == key) {
			table[i].unknown |= table[i].size != size;
			table[i].size = size;
			table[i].runs++;
			return;
		}
		if (!table[i].used && free_slot == NULL)
			free_slot = &table[i];
	}
	if (free_slot == NULL)
		return;
	*free_slot = (struct window_cursor){ .key = key, .size = size,
	    .runs = 1, .used = true };
}

#endif	/* _PCIEBENCH_WINDOW_H_ */
