/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the device windows and the memory attribute policy of the
 * forced device mappings: every edge of every window and of the RAM, the
 * overlap against wide arithmetic, the policy against the table, the state
 * that is read once, and the windows that are ordered and apart.
 */

#include <sys/param.h>
#include <sys/mman.h>

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <linux/pcie_mappings.h>
#include <sys/platform_quirks.h>

#include <atf-c.h>

#include "fixtures.h"
#include "fixtures/fixture_memory.h"

#include "weird_mappings_common.h"

/*
 * The edge of every window, byte for byte: for every size from one to a few
 * bytes, the range that ends exactly at the start of a window, one byte
 * into it, the range that starts at the last byte of it, and exactly at its
 * end.  Limit and limit + 1, on both sides.
 */
ATF_TC_WITHOUT_HEAD(weird_every_window_edge_byte_for_byte);
ATF_TC_BODY(weird_every_window_edge_byte_for_byte, tc)
{
	uint64_t pa, size;
	unsigned int w, k;
	int want, got;

	for (w = 0; w < nitems(windows); w++)
		for (k = 0; k < 2 * NEAR + 1; k++)
			for (size = 1; size <= 2 * NEAR + 1; size++) {
				/* The start edge, and the end edge. */
				pa = around(windows[w].start, k);
				want = ref_in_window(pa, size, NULL, 0);
				got = fixture_range(pa, size, NULL, 0);
				ATF_CHECK_MSG(got == want, "window %u start: pa "
				    "%#jx size %ju", w, (uintmax_t)pa,
				    (uintmax_t)size);
				pa = around(windows[w].end, k);
				want = ref_in_window(pa, size, NULL, 0);
				got = fixture_range(pa, size, NULL, 0);
				ATF_CHECK_MSG(got == want, "window %u end: pa "
				    "%#jx size %ju", w, (uintmax_t)pa,
				    (uintmax_t)size);
			}
	/* The exact edges, spelled out. */
	ATF_CHECK(fixture_range(FIXTURE_WINDOW_LOW_END - 1, 1,
	    NULL, 0));
	ATF_CHECK(!fixture_range(FIXTURE_WINDOW_LOW_END, 1,
	    NULL, 0));
	ATF_CHECK(fixture_range(FIXTURE_WINDOW_LOW_END - 1, 2,
	    NULL, 0));
	ATF_CHECK(!fixture_range(FIXTURE_WINDOW_HIGH0_START - 1,
	    1, NULL, 0));
	ATF_CHECK(fixture_range(FIXTURE_WINDOW_HIGH0_START - 1,
	    2, NULL, 0));
	ATF_CHECK(fixture_range(FIXTURE_WINDOW_HIGH0_END - 1, 1,
	    NULL, 0));
	ATF_CHECK(!fixture_range(FIXTURE_WINDOW_HIGH0_END, 1,
	    NULL, 0));
	ATF_CHECK(!fixture_range(FIXTURE_WINDOW_HIGH1_START - 1,
	    1, NULL, 0));
	ATF_CHECK(fixture_range(FIXTURE_WINDOW_HIGH1_START, 1,
	    NULL, 0));
	ATF_CHECK(fixture_range(FIXTURE_WINDOW_HIGH1_END - 1, 1,
	    NULL, 0));
	ATF_CHECK(!fixture_range(FIXTURE_WINDOW_HIGH1_END, 1,
	    NULL, 0));
}

/*
 * RAM edges, byte for byte: a range that ends exactly where RAM starts is
 * not RAM, one byte further is; a range that starts exactly where RAM
 * ends is not RAM, one byte earlier is; and RAM that is inside a window
 * takes the range out of the window.
 */
ATF_TC_WITHOUT_HEAD(weird_every_ram_edge_byte_for_byte);
ATF_TC_BODY(weird_every_ram_edge_byte_for_byte, tc)
{
	static const uint64_t ram[] = { 0x40000000ULL, 0x80000000ULL,
	    0x200000100000ULL, 0x200000200000ULL };
	uint64_t pa, size;
	unsigned int e, k;

	for (e = 0; e < nitems(ram); e++)
		for (k = 0; k < 2 * NEAR + 1; k++)
			for (size = 1; size <= 2 * NEAR + 1; size++) {
				pa = around(ram[e], k);
				ATF_CHECK_MSG(lkpi_pcie_mappings_in_ram(pa,
				    size, ram, nitems(ram)) ==
				    ref_in_ram(pa, size, ram, nitems(ram)),
				    "edge %u pa %#jx size %ju", e,
				    (uintmax_t)pa, (uintmax_t)size);
				ATF_CHECK_MSG(fixture_range(pa, size,
				    ram, nitems(ram)) == ref_in_window(pa, size,
				    ram, nitems(ram)), "range edge %u pa %#jx "
				    "size %ju", e, (uintmax_t)pa,
				    (uintmax_t)size);
			}
	/* The edges, spelled out. */
	ATF_CHECK(!lkpi_pcie_mappings_in_ram(0x3fffffffULL, 1, ram, 2));
	ATF_CHECK(lkpi_pcie_mappings_in_ram(0x3fffffffULL, 2, ram, 2));
	ATF_CHECK(lkpi_pcie_mappings_in_ram(0x7fffffffULL, 1, ram, 2));
	ATF_CHECK(!lkpi_pcie_mappings_in_ram(0x80000000ULL, 1, ram, 2));
	/* An odd count leaves the last number out: a pair needs two. */
	ATF_CHECK(!lkpi_pcie_mappings_in_ram(0x50000000ULL, 1, ram, 1));
	ATF_CHECK(!lkpi_pcie_mappings_in_ram(0x50000000ULL, 1, ram, 0));
	ATF_CHECK(lkpi_pcie_mappings_in_ram(0x50000000ULL, 1, ram, 3));
	ATF_CHECK(!lkpi_pcie_mappings_in_ram(0x200000150000ULL, 1, ram, 3));
	ATF_CHECK(lkpi_pcie_mappings_in_ram(0x200000150000ULL, 1, ram, 4));
}

/*
 * The overlap of two ranges against arithmetic of 128 bits: random
 * ranges, ranges at the ends of the address space, sizes that wrap, and
 * sizes of nothing.
 */
ATF_TC_WITHOUT_HEAD(weird_overlap_against_wide_arithmetic);
ATF_TC_BODY(weird_overlap_against_wide_arithmetic, tc)
{
	static const uint64_t edges[] = { 0, 1, 0x1000, 0x7fffffffULL,
	    0x80000000ULL, UINT64_MAX / 2, UINT64_MAX - 1, UINT64_MAX };
	uint64_t pa, size, start, end;
	unsigned int i, k;

	rng_seed(1);
	for (i = 0; i < MAPPINGS_RANDOM_CASES; i++) {
		pa = below(2) ? rng64() : edges[below(nitems(edges))] +
		    below(2 * NEAR + 1) - NEAR;
		size = below(2) ? rng64() >> below(64) :
		    edges[below(nitems(edges))] + below(2 * NEAR + 1) - NEAR;
		start = below(2) ? rng64() : edges[below(nitems(edges))];
		end = below(2) ? rng64() : edges[below(nitems(edges))];
		if (start >= end) {
			uint64_t t = start;

			start = end;
			end = t;
		}
		if (start == end)
			continue;
		ATF_CHECK_MSG(lkpi_pcie_mappings_overlap(pa, size, start,
		    end) == ref_overlap(pa, size, start, end), "seed 0x%jx: "
		    "pa %#jx size %#jx [%#jx, %#jx)", (uintmax_t)seed_used,
		    (uintmax_t)pa, (uintmax_t)size, (uintmax_t)start,
		    (uintmax_t)end);
	}
	for (k = 0; k < nitems(edges); k++)
		ATF_CHECK(!lkpi_pcie_mappings_overlap(edges[k], 0, 0,
		    UINT64_MAX));
}

/*
 * A range of RAM with nothing in it overlaps nothing: a range that is
 * empty is not a place.
 */
ATF_TC_WITHOUT_HEAD(weird_an_empty_ram_range_overlaps_nothing);
ATF_TC_BODY(weird_an_empty_ram_range_overlaps_nothing, tc)
{
	static const uint64_t empty[] = { 0x40000000ULL, 0x40000000ULL };

	ATF_CHECK(!lkpi_pcie_mappings_overlap(0x3fff0000ULL, 0x20000,
	    0x40000000ULL, 0x40000000ULL));
	ATF_CHECK(!lkpi_pcie_mappings_in_ram(0x3fff0000ULL, 0x20000, empty, 2));
}

/* A random RAM map: start and end pairs, each range with a size. */
static unsigned int
random_ram(uint64_t *ram)
{
	uint64_t edge;
	unsigned int nram, k;

	nram = below(MAX_RAM_ENTRIES + 1);
	for (k = 0; k < nram; k++) {
		if (k % 2 == 0) {
			edge = windows[below(nitems(windows))].start;
			ram[k] = below(3) == 0 ? rng64() >> 1 :
			    edge + below(1 << 20);
			continue;
		}
		ram[k] = ram[k - 1] + 1 + (below(2) != 0 ?
		    rng64() >> below(64) >> 1 : below(1 << 20));
		/* A range ends at the end of the space. */
		if (ram[k] <= ram[k - 1])
			ram[k] = UINT64_MAX;
	}
	return (nram);
}

/* A random address near an edge of a window, and a random size. */
static void
random_range(uint64_t *pa, uint64_t *size)
{
	uint64_t edge;
	unsigned int w;

	w = below(nitems(windows));
	edge = below(2) ? windows[w].start : windows[w].end;
	*pa = below(4) == 0 ? rng64() : edge + below(2 * NEAR + 1) - NEAR;
	*size = below(4) == 0 ? rng64() >> below(64) : below(2 * NEAR + 2);
}

/* What a program's mapping, RAM and the rest of the space must get. */
static void
check_scopes(int mode, int scope, uint64_t pa, uint64_t size, int attr,
    int got, const uint64_t *ram, unsigned int nram)
{

	/* A program's mapping is never Device inside a window. */
	if (mode != LKMAP_MODE_OFF && scope == LKMAP_SCOPE_USER &&
	    ref_in_window(pa, size, ram, nram) && attr != OTHER &&
	    attr != DEV)
		ATF_CHECK(got != DEV);
	if (mode != LKMAP_MODE_OFF && scope == LKMAP_SCOPE_USER &&
	    ref_in_window(pa, size, ram, nram) && attr == DEV)
		ATF_CHECK_EQ(got, UC);
	/* RAM is never changed, nor anything outside the windows. */
	if (ref_in_ram(pa, size, ram, nram) ||
	    !ref_in_window(pa, size, ram, nram))
		ATF_CHECK_EQ(got, attr);
}

/*
 * The decision against the table, with random RAM maps (empty, odd, in
 * any order, overlapping the windows and each other), random addresses and
 * sizes near the edges, every mode and scope, every attribute and a few
 * that are none of them: the attribute is the one of the table.  The policy
 * off is the identity, and what the policy gives is a fixed point: asking
 * again with the answer gives the answer.
 */
ATF_TC_WITHOUT_HEAD(weird_policy_against_the_table);
ATF_TC_BODY(weird_policy_against_the_table, tc)
{
	static const int attrs[] = { UC, WC, DEV, OTHER, 0, -1, INT_MAX,
	    INT_MIN, 5, 6 };
	static const int modes[] = { LKMAP_MODE_OFF, LKMAP_MODE_KERNEL };
	uint64_t ram[MAX_RAM_ENTRIES], pa, size;
	unsigned int i, nram;
	int mode, scope, attr, got, want, again;

	rng_seed(2);
	for (i = 0; i < MAPPINGS_RANDOM_CASES; i++) {
		nram = random_ram(ram);
		random_range(&pa, &size);
		mode = modes[below(nitems(modes))];
		scope = (int)below(3);
		attr = attrs[below(nitems(attrs))];
		got = lkpi_pcie_mappings_memattr(mode, scope, pa, size, attr,
		    &at, ram, nram);
		want = ref_attr(mode, scope, pa, size, attr, ram, nram);
		ATF_CHECK_MSG(got == want, "seed 0x%jx case %u: mode %d scope "
		    "%d pa %#jx size %#jx attr %d: got %d, want %d",
		    (uintmax_t)seed_used, i, mode, scope, (uintmax_t)pa,
		    (uintmax_t)size, attr, got, want);
		/* The answer is stable. */
		again = lkpi_pcie_mappings_memattr(mode, scope, pa, size, got,
		    &at, ram, nram);
		ATF_CHECK_MSG(again == got, "seed 0x%jx case %u: not stable: "
		    "%d then %d", (uintmax_t)seed_used, i, got, again);
		check_scopes(mode, scope, pa, size, attr, got, ram, nram);
	}
}

/*
 * The functions that read the state in effect read it exactly once, for
 * every mode, scope and range, and give what the function that takes the
 * mode gives.
 */
static int get_calls;
static int get_value;

static int
get_counted(void)
{

	get_calls++;
	return (get_value);
}

ATF_TC_WITHOUT_HEAD(weird_the_state_is_read_exactly_once);
ATF_TC_BODY(weird_the_state_is_read_exactly_once, tc)
{
	static const int values[] = { 0, 1, 2, -1, INT_MAX, INT_MIN };
	uint64_t pa, size;
	unsigned int i, v, w;
	int attr, scope, got, want;

	rng_seed(3);
	for (i = 0; i < MAPPINGS_RANDOM_CASES / 10; i++) {
		v = below(nitems(values));
		get_value = values[v];
		w = below(nitems(windows));
		pa = windows[w].start + below(2 * NEAR + 1) - NEAR;
		size = below(2 * NEAR + 2);
		attr = (int)below(5);
		scope = (int)below(3);

		get_calls = 0;
		got = lkpi_pcie_mappings_memattr_get(get_counted, pa, size,
		    attr, scope, &at, NULL, 0);
		want = lkpi_pcie_mappings_memattr(
		    lkpi_pcie_mappings_mode(values[v]), scope, pa, size, attr,
		    &at, NULL, 0);
		ATF_CHECK_EQ(got, want);
		ATF_CHECK_EQ(get_calls, 1);

		get_calls = 0;
		got = lkpi_pcie_mappings_user_memattr_get(get_counted, pa, size,
		    attr, &at, NULL, 0);
		want = lkpi_pcie_mappings_user_memattr(
		    lkpi_pcie_mappings_mode(values[v]), pa, size, attr, &at,
		    NULL, 0);
		ATF_CHECK_EQ(got, want);
		ATF_CHECK_EQ(get_calls, 1);

		get_calls = 0;
		got = lkpi_pcie_mappings_ioremap_wc_attr_get(get_counted, pa,
		    size, &at, NULL, 0);
		want = lkpi_pcie_mappings_ioremap_wc_attr(
		    lkpi_pcie_mappings_mode(values[v]), pa, size, &at, NULL, 0);
		ATF_CHECK_EQ(got, want);
		ATF_CHECK_EQ(get_calls, 1);
	}
	/* Any state that is not zero is the policy in effect. */
	for (v = 0; v < nitems(values); v++)
		ATF_CHECK_EQ(lkpi_pcie_mappings_mode(values[v]),
		    values[v] != 0 ? LKMAP_MODE_KERNEL : LKMAP_MODE_OFF);
}

/* The knobs of the registry that the windows come from. */
ATF_TC_WITHOUT_HEAD(weird_the_windows_are_ordered_and_apart);
ATF_TC_BODY(weird_the_windows_are_ordered_and_apart, tc)
{
	unsigned int i;

	/* The numbers themselves: the windows the platforms need. */
	ATF_CHECK_EQ(FIXTURE_WINDOW_LOW_END, LOW_WINDOW_END);
	ATF_CHECK_EQ(FIXTURE_WINDOW_HIGH0_START, HIGH0_WINDOW_START);
	ATF_CHECK_EQ(FIXTURE_WINDOW_HIGH0_END, HIGH0_WINDOW_END);
	ATF_CHECK_EQ(FIXTURE_WINDOW_HIGH1_START, HIGH1_WINDOW_START);
	ATF_CHECK_EQ(FIXTURE_WINDOW_HIGH1_END, HIGH1_WINDOW_END);
	for (i = 0; i < nitems(windows); i++) {
		ATF_CHECK(windows[i].start < windows[i].end);
		if (i > 0)
			ATF_CHECK(windows[i - 1].end <= windows[i].start);
	}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_every_window_edge_byte_for_byte);
	ATF_TP_ADD_TC(tp, weird_every_ram_edge_byte_for_byte);
	ATF_TP_ADD_TC(tp, weird_overlap_against_wide_arithmetic);
	ATF_TP_ADD_TC(tp, weird_an_empty_ram_range_overlaps_nothing);
	ATF_TP_ADD_TC(tp, weird_policy_against_the_table);
	ATF_TP_ADD_TC(tp, weird_the_state_is_read_exactly_once);
	ATF_TP_ADD_TC(tp, weird_the_windows_are_ordered_and_apart);
	return (atf_no_error());
}
