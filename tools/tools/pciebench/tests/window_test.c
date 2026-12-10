/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The window each attribute reads, and the size the BAR allows. */

#include "check.h"
#include "../shared/window.h"

#define	PAGE		4096ULL
#define	KIB		1024ULL
#define	MIB		(KIB * KIB)
#define	ATTRS		2
#define	SPAN		(4 * MIB)
#define	BIG_BAR		(256 * MIB)
#define	SMALL_BAR	(8 * MIB)
#define	TABLE_ROOM	2
#define	PRIOR_UNSET	99
#define	BAR_A		0x1000
#define	BAR_B		0x9000
#define	BAR_C		0x5000
#define	RUN_FIRST	0
#define	RUN_SECOND	1
#define	RUN_THIRD	2
#define	RUNS_TRIED	50
#define	WINDOWS_TRIED	12

/* The turn of a BAR: what came before it, and whether that is known. */
static bool
peek(struct window_cursor *tab, uint64_t key, uint64_t size, uint64_t *prior)
{

	return (window_cursor_peek(tab, TABLE_ROOM, key, size, prior));
}

/* A run read its windows: count it. */
static void
done(struct window_cursor *tab, uint64_t key, uint64_t size)
{

	window_cursor_done(tab, TABLE_ROOM, key, size);
}

static void
test_cursor(void)
{
	struct window_cursor tab[TABLE_ROOM] = { { 0 }, { 0 } };
	uint64_t prior = PRIOR_UNSET;

	/* A BAR not seen before is known, at its first run; looking again does
	 * not count a run, only a run that read its windows does. */
	CHECK(peek(tab, BAR_A, SPAN, &prior) && prior == RUN_FIRST);
	CHECK(peek(tab, BAR_A, SPAN, &prior) && prior == RUN_FIRST);
	done(tab, BAR_A, SPAN);
	CHECK(peek(tab, BAR_A, SPAN, &prior) && prior == RUN_SECOND);
	/* Runs are counted per BAR. */
	done(tab, BAR_B, SPAN);
	done(tab, BAR_A, SPAN);
	CHECK(peek(tab, BAR_B, SPAN, &prior) && prior == RUN_SECOND);
	CHECK(peek(tab, BAR_A, SPAN, &prior) && prior == RUN_THIRD);
	/* A third BAR does not fit: not known, and nothing is kept for it. */
	prior = PRIOR_UNSET;
	CHECK(!peek(tab, BAR_C, SPAN, &prior));
	CHECK(prior == RUN_FIRST);
	done(tab, BAR_C, SPAN);
	CHECK(!peek(tab, BAR_C, SPAN, &prior));
	CHECK(peek(tab, BAR_A, SPAN, &prior) && prior == RUN_THIRD);
}

/* A run that fails before it reads anything is not counted. */
static void
test_a_run_that_read_nothing_is_not_counted(void)
{
	struct window_cursor tab[TABLE_ROOM] = { { 0 }, { 0 } };
	uint64_t prior = PRIOR_UNSET;

	done(tab, BAR_A, SPAN);
	CHECK(peek(tab, BAR_A, SPAN, &prior) && prior == RUN_SECOND);
	/* (the run fails here: it is not counted) */
	CHECK(peek(tab, BAR_A, SPAN, &prior) && prior == RUN_SECOND);
}

/* A window of another size covers bytes that the others read: not known. */
static void
test_a_change_of_size_is_not_known(void)
{
	struct window_cursor tab[TABLE_ROOM] = { { 0 }, { 0 } };
	uint64_t prior = PRIOR_UNSET;

	done(tab, BAR_A, SPAN);
	CHECK(!peek(tab, BAR_A, SPAN / ATTRS, &prior));
	done(tab, BAR_A, SPAN / ATTRS);
	/* It stays unknown, whatever size comes next, even the first one. */
	CHECK(!peek(tab, BAR_A, SPAN / ATTRS, &prior));
	CHECK(!peek(tab, BAR_A, SPAN, &prior));
}

/* A key of 0 is a BAR like any other. */
static void
test_a_key_of_zero(void)
{
	struct window_cursor tab[TABLE_ROOM] = { { 0 }, { 0 } };
	uint64_t prior = PRIOR_UNSET;

	CHECK(peek(tab, 0, SPAN, &prior) && prior == RUN_FIRST);
	done(tab, 0, SPAN);
	CHECK(peek(tab, 0, SPAN, &prior) && prior == RUN_SECOND);
}

int
main(void)
{

	test_cursor();
	test_a_run_that_read_nothing_is_not_counted();
	test_a_change_of_size_is_not_known();
	test_a_key_of_zero();
	/* A window of the span when the BAR holds a window per attribute. */
	CHECK(bar_window_size(SPAN, BIG_BAR, ATTRS, PAGE) == SPAN);
	CHECK(bar_window_size(SPAN, SMALL_BAR, ATTRS, PAGE) == SPAN);
	/* A small BAR gives each attribute half, in whole pages. */
	CHECK(bar_window_size(SPAN, 2 * MIB, ATTRS, PAGE) == MIB);
	CHECK(bar_window_size(SPAN, 3 * PAGE, ATTRS, PAGE) == PAGE);
	/* Fewer than one page each: no window. */
	CHECK(bar_window_size(SPAN, 2 * PAGE - 1, ATTRS, PAGE) == 0);
	CHECK(bar_window_size(SPAN, 0, ATTRS, PAGE) == 0);
	/* The span is cut to whole pages. */
	CHECK(bar_window_size(PAGE + ATTRS, BIG_BAR, ATTRS, PAGE) == PAGE);
	/* The windows that the attributes take never overlap, run after run. */
	for (uint64_t nwin = ATTRS; nwin < WINDOWS_TRIED; nwin++) {
		for (uint64_t run = 0; run < RUNS_TRIED; run++)
			CHECK(bar_window_index(run, 0, ATTRS, nwin) !=
			    bar_window_index(run, 1, ATTRS, nwin));
	}
	return (CHECK_DONE());
}
