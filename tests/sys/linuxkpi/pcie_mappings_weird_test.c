/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Adversarial tests for the forced device mappings: the policy against a
 * reference (a table of what each request must become, and exact byte
 * boundaries at the edges of every window and of every RAM range), random
 * RAM maps, nonsense in every argument, and the bulk copies and fills that
 * the policy turns into naturally aligned accesses, run on the code of
 * <linux/io.h> at every alignment and every count with an unreadable page
 * on each side.
 *
 * Seeded and reproducible: the seed is printed, the default is fixed, and
 * PCIE_MAPPINGS_TEST_SEED=<number> in the environment replays another.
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

#define	SEED_ENV		"PCIE_MAPPINGS_TEST_SEED"
#define	SEED_DEFAULT		0x9e3779b97f4a7c15ULL
#define	RNG_MULTIPLIER		0x2545f4914f6cdd1dULL
#define	RNG_SHIFT_A		12
#define	RNG_SHIFT_B		25
#define	RNG_SHIFT_C		27
#define	RNG_HIGH_SHIFT		32
#define	RANDOM_CASES		200000
#define	MAX_RAM_ENTRIES		6
#define	NEAR			3
/* The device windows of the platforms the registry knows. */
#define	LOW_WINDOW_END		0x80000000ULL
#define	HIGH0_WINDOW_START	0x200000000000ULL
#define	HIGH0_WINDOW_END	0x400000000000ULL
#define	HIGH1_WINDOW_START	0x600000000000ULL
#define	HIGH1_WINDOW_END	0x800000000000ULL

/* Distinct stand-ins for VM_MEMATTR_UNCACHEABLE, _WRITE_COMBINING, _DEVICE. */
#define	UC	1
#define	WC	2
#define	DEV	3
#define	OTHER	4

static uint64_t rng_state;
static uint64_t seed_used;

static void
rng_seed(uint64_t salt)
{
	const char *s;

	s = getenv(SEED_ENV);
	seed_used = (s != NULL && *s != '\0') ? strtoull(s, NULL, 0) :
	    SEED_DEFAULT;
	if (seed_used == 0)
		seed_used = SEED_DEFAULT;
	rng_state = seed_used + salt * RNG_MULTIPLIER;
	printf("seed: 0x%jx\n", (uintmax_t)seed_used);
}

static uint64_t
rng64(void)
{

	rng_state ^= rng_state >> RNG_SHIFT_A;
	rng_state ^= rng_state << RNG_SHIFT_B;
	rng_state ^= rng_state >> RNG_SHIFT_C;
	return (rng_state * RNG_MULTIPLIER);
}

static uint32_t
below(uint32_t n)
{

	return ((uint32_t)(rng64() >> RNG_HIGH_SHIFT) % n);
}

/* The windows of the registry, as the reference has them. */
static const struct platform_window windows[] = {
	{ 0, PQ_ALTRA_WINDOW_LOW_END },
	{ PQ_ALTRA_WINDOW_HIGH0_START, PQ_ALTRA_WINDOW_HIGH0_END },
	{ PQ_ALTRA_WINDOW_HIGH1_START, PQ_ALTRA_WINDOW_HIGH1_END },
};

static const struct lkpi_pcie_mappings_attrs at = {
	.uc = UC, .wc = WC, .dev = DEV,
	.windows = windows, .nwindows = nitems(windows)
};

static int
altra_range(uint64_t pa, uint64_t size, const uint64_t *r, u_int nr)
{

	return (lkpi_pcie_mappings_range(pa, size, r, nr, windows,
	    nitems(windows)));
}

/* Does [pa, pa + size) overlap [start, end)?  Arithmetic of 128 bits. */
static int
ref_overlap(uint64_t pa, uint64_t size, uint64_t start, uint64_t end)
{

	if (size == 0 || start >= end)
		return (0);
	return (pa < end && (__uint128_t)pa + size > start);
}

static int
ref_in_ram(uint64_t pa, uint64_t size, const uint64_t *ram, u_int nram)
{
	u_int i;

	for (i = 0; i + 1 < nram; i += 2)
		if (ref_overlap(pa, size, ram[i], ram[i + 1]))
			return (1);
	return (0);
}

static int
ref_in_window(uint64_t pa, uint64_t size, const uint64_t *ram, u_int nram)
{
	u_int i;

	if (ref_in_ram(pa, size, ram, nram))
		return (0);
	for (i = 0; i < nitems(windows); i++)
		if (ref_overlap(pa, size, windows[i].start, windows[i].end))
			return (1);
	return (0);
}

/* What the policy must make of a request: the table of the header. */
static int
ref_attr(int mode, int scope, uint64_t pa, uint64_t size, int attr,
    const uint64_t *ram, u_int nram)
{
	int in_window;

	if (mode == LKMAP_MODE_OFF)
		return (attr);
	in_window = ref_in_window(pa, size, ram, nram);
	if (!in_window)
		return (attr);
	switch (scope) {
	case LKMAP_SCOPE_KERNEL:
		return (attr == UC || attr == WC ? DEV : attr);
	case LKMAP_SCOPE_USER:
		return (attr == UC || attr == WC || attr == DEV ? UC : attr);
	default:
		/* The pages of vmap_pfn(): Device is kept, WC is UC. */
		if (attr == WC)
			return (UC);
		return (attr);
	}
}

/* The addresses worth trying around the edge of a range. */
static uint64_t
around(uint64_t edge, unsigned int k)
{

	return (edge + k - NEAR);
}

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
				got = altra_range(pa, size, NULL, 0);
				ATF_CHECK_MSG(got == want, "window %u start: pa "
				    "%#jx size %ju", w, (uintmax_t)pa,
				    (uintmax_t)size);
				pa = around(windows[w].end, k);
				want = ref_in_window(pa, size, NULL, 0);
				got = altra_range(pa, size, NULL, 0);
				ATF_CHECK_MSG(got == want, "window %u end: pa "
				    "%#jx size %ju", w, (uintmax_t)pa,
				    (uintmax_t)size);
			}
	/* The exact edges, spelled out. */
	ATF_CHECK(altra_range(PQ_ALTRA_WINDOW_LOW_END - 1, 1,
	    NULL, 0));
	ATF_CHECK(!altra_range(PQ_ALTRA_WINDOW_LOW_END, 1,
	    NULL, 0));
	ATF_CHECK(altra_range(PQ_ALTRA_WINDOW_LOW_END - 1, 2,
	    NULL, 0));
	ATF_CHECK(!altra_range(PQ_ALTRA_WINDOW_HIGH0_START - 1,
	    1, NULL, 0));
	ATF_CHECK(altra_range(PQ_ALTRA_WINDOW_HIGH0_START - 1,
	    2, NULL, 0));
	ATF_CHECK(altra_range(PQ_ALTRA_WINDOW_HIGH0_END - 1, 1,
	    NULL, 0));
	ATF_CHECK(!altra_range(PQ_ALTRA_WINDOW_HIGH0_END, 1,
	    NULL, 0));
	ATF_CHECK(!altra_range(PQ_ALTRA_WINDOW_HIGH1_START - 1,
	    1, NULL, 0));
	ATF_CHECK(altra_range(PQ_ALTRA_WINDOW_HIGH1_START, 1,
	    NULL, 0));
	ATF_CHECK(altra_range(PQ_ALTRA_WINDOW_HIGH1_END - 1, 1,
	    NULL, 0));
	ATF_CHECK(!altra_range(PQ_ALTRA_WINDOW_HIGH1_END, 1,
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
				ATF_CHECK_MSG(altra_range(pa, size,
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
	for (i = 0; i < RANDOM_CASES; i++) {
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
	uint64_t ram[MAX_RAM_ENTRIES], pa, size, edge;
	unsigned int i, nram, k, w;
	int mode, scope, attr, got, want, again;

	rng_seed(2);
	for (i = 0; i < RANDOM_CASES; i++) {
		nram = below(MAX_RAM_ENTRIES + 1);
		/* Start and end pairs, each range with a size, as RAM has. */
		for (k = 0; k < nram; k++) {
			if (k % 2 == 0) {
				edge = windows[below(nitems(windows))].start;
				ram[k] = below(3) == 0 ? rng64() >> 1 :
				    edge + below(1 << 20);
			} else {
				ram[k] = ram[k - 1] + 1 + (below(2) != 0 ?
				    rng64() >> below(64) >> 1 : below(1 << 20));
				/* A range ends at the end of the space. */
				if (ram[k] <= ram[k - 1])
					ram[k] = UINT64_MAX;
			}
		}
		w = below(nitems(windows));
		edge = below(2) ? windows[w].start : windows[w].end;
		pa = below(4) == 0 ? rng64() : edge + below(2 * NEAR + 1) -
		    NEAR;
		size = below(4) == 0 ? rng64() >> below(64) : below(2 * NEAR + 2);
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
	for (i = 0; i < RANDOM_CASES / 10; i++) {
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

/*
 * The write-combining attribute and the final one of ioremap_wc(): with
 * the policy off the stock write-combining, with it a window is Device
 * and anything else is uncacheable, at every edge of every window and
 * with every RAM range.
 */
ATF_TC_WITHOUT_HEAD(weird_ioremap_wc_at_every_edge);
ATF_TC_BODY(weird_ioremap_wc_at_every_edge, tc)
{
	uint64_t pa, size;
	unsigned int w, k, mode;
	int want;

	ATF_CHECK_EQ(lkpi_pcie_mappings_wc_attr(LKMAP_MODE_OFF, WC, UC), WC);
	ATF_CHECK_EQ(lkpi_pcie_mappings_wc_attr(LKMAP_MODE_KERNEL, WC, UC),
	    UC);
	ATF_CHECK_EQ(lkpi_pcie_mappings_wc_attr(2, WC, UC), UC);
	ATF_CHECK_EQ(lkpi_pcie_mappings_wc_attr(-1, WC, UC), UC);
	for (mode = LKMAP_MODE_OFF; mode <= LKMAP_MODE_KERNEL; mode++)
		for (w = 0; w < nitems(windows); w++)
			for (k = 0; k < 2 * NEAR + 1; k++)
				for (size = 1; size <= NEAR; size++) {
					pa = around(windows[w].end, k);
					want = mode == LKMAP_MODE_OFF ? WC :
					    ref_in_window(pa, size, NULL, 0) ?
					    DEV : UC;
					ATF_CHECK_MSG(
					    lkpi_pcie_mappings_ioremap_wc_attr(
					    mode, pa, size, &at, NULL, 0) ==
					    want, "mode %u window %u pa %#jx "
					    "size %ju", mode, w,
					    (uintmax_t)pa, (uintmax_t)size);
				}
}

/* The knobs of the registry that the windows come from. */
ATF_TC_WITHOUT_HEAD(weird_the_windows_are_ordered_and_apart);
ATF_TC_BODY(weird_the_windows_are_ordered_and_apart, tc)
{
	unsigned int i;

	/* The numbers themselves: the windows the platforms need. */
	ATF_CHECK_EQ(PQ_ALTRA_WINDOW_LOW_END, LOW_WINDOW_END);
	ATF_CHECK_EQ(PQ_ALTRA_WINDOW_HIGH0_START, HIGH0_WINDOW_START);
	ATF_CHECK_EQ(PQ_ALTRA_WINDOW_HIGH0_END, HIGH0_WINDOW_END);
	ATF_CHECK_EQ(PQ_ALTRA_WINDOW_HIGH1_START, HIGH1_WINDOW_START);
	ATF_CHECK_EQ(PQ_ALTRA_WINDOW_HIGH1_END, HIGH1_WINDOW_END);
	for (i = 0; i < nitems(windows); i++) {
		ATF_CHECK(windows[i].start < windows[i].end);
		if (i > 0)
			ATF_CHECK(windows[i - 1].end <= windows[i].start);
	}
}

/*
 * The bulk copies and fills of <linux/io.h> on arm64, as the kernel has
 * them: extracted whole by extract_io.sh.
 */
static int io_forced;

static int platform_pcie_mappings_peek(void);

#define	__io_ar()	do { } while (0)
#define	__io_bw()	do { } while (0)
#define	__io_aw()	do { } while (0)

#include "io_extract.inc"

static int
platform_pcie_mappings_peek(void)
{

	return (io_forced);
}

#define	IO_LONGEST		80
#define	IO_ALIGNMENTS		16
#define	IO_CANARY		0xa5

/*
 * A page of memory between two unreadable pages, for a copy or a fill to
 * be done in.  A region of any size and of any alignment is placed in it
 * at most fifteen bytes short of the unreadable page after it: overrunning
 * the region reaches the canary first, and a long overrun is a fault.
 */
struct fence {
	char	*map;
	size_t	maplen;
	char	*body;		/* the readable page */
	char	*end;		/* the unreadable page after it */
};

static void
fence_alloc(struct fence *f)
{
	long page;

	page = sysconf(_SC_PAGESIZE);
	ATF_REQUIRE(page > 0);
	f->maplen = 3 * (size_t)page;
	f->map = mmap(NULL, f->maplen, PROT_READ | PROT_WRITE,
	    MAP_ANON | MAP_PRIVATE, -1, 0);
	ATF_REQUIRE(f->map != MAP_FAILED);
	ATF_REQUIRE_EQ(mprotect(f->map, (size_t)page, PROT_NONE), 0);
	ATF_REQUIRE_EQ(mprotect(f->map + 2 * (size_t)page, (size_t)page,
	    PROT_NONE), 0);
	f->body = f->map + page;
	f->end = f->map + 2 * (size_t)page;
}

static void
fence_free(struct fence *f)
{

	ATF_REQUIRE_EQ(munmap(f->map, f->maplen), 0);
}

static void
fence_clear(struct fence *f)
{

	memset(f->body, IO_CANARY, (size_t)(f->end - f->body));
}

/* A region of "count" bytes at the alignment, ending just before the fence. */
static char *
fence_place(const struct fence *f, size_t count, unsigned int align)
{
	size_t gap;

	gap = (IO_ALIGNMENTS - ((count + align) % IO_ALIGNMENTS)) %
	    IO_ALIGNMENTS;
	return (f->end - gap - count);
}

/* Nothing but the canary outside the region [p, p + count) in the page. */
static int
fence_untouched_around(const struct fence *f, const char *p, size_t count)
{
	const char *c;

	for (c = f->body; c < f->end; c++) {
		if (c >= p && c < p + count)
			continue;
		if ((unsigned char)*c != IO_CANARY)
			return (0);
	}
	return (1);
}

/*
 * Every count from nothing to past a few words, every alignment of both
 * sides, with and without the forced mappings: the bytes arrive exactly,
 * and nothing next to them is touched, in the page or past it.
 */
ATF_TC_WITHOUT_HEAD(weird_bulk_copies_every_alignment_and_count);
ATF_TC_BODY(weird_bulk_copies_every_alignment_and_count, tc)
{
	struct fence src, dst;
	uint8_t expect[IO_LONGEST];
	char *s, *d;
	size_t count, i;
	unsigned int sa, da, forced, dir;

	rng_seed(4);
	fence_alloc(&src);
	fence_alloc(&dst);
	for (forced = 0; forced < 2; forced++)
	for (dir = 0; dir < 2; dir++)
	for (count = 0; count <= IO_LONGEST; count++)
	for (sa = 0; sa < IO_ALIGNMENTS; sa++)
	for (da = 0; da < IO_ALIGNMENTS; da += 3) {
		io_forced = (int)forced;
		fence_clear(&src);
		fence_clear(&dst);
		s = fence_place(&src, count, sa);
		d = fence_place(&dst, count, da);
		ATF_REQUIRE_EQ((uintptr_t)s % IO_ALIGNMENTS, sa);
		ATF_REQUIRE_EQ((uintptr_t)d % IO_ALIGNMENTS, da);
		for (i = 0; i < count; i++)
			s[i] = (char)below(256);
		memcpy(expect, s, count);
		if (dir == 0)
			memcpy_fromio(d, s, count);
		else
			memcpy_toio(d, s, count);
		ATF_REQUIRE_MSG(memcmp(d, expect, count) == 0, "forced %u dir "
		    "%u count %zu src +%u dst +%u", forced, dir, count, sa, da);
		ATF_REQUIRE_MSG(fence_untouched_around(&dst, d, count),
		    "forced %u dir %u count %zu src +%u dst +%u: wrote "
		    "outside the region", forced, dir, count, sa, da);
		ATF_REQUIRE_MSG(memcmp(s, expect, count) == 0 &&
		    fence_untouched_around(&src, s, count), "the source "
		    "changed");
	}
	fence_free(&src);
	fence_free(&dst);
}

/* Fills: every count, every alignment, every byte value, nothing around. */
ATF_TC_WITHOUT_HEAD(weird_bulk_fill_every_alignment_count_and_value);
ATF_TC_BODY(weird_bulk_fill_every_alignment_count_and_value, tc)
{
	static const int values[] = { 0, 1, 0x7f, 0x80, 0xff, 0x100, 0x1ff,
	    -1, INT_MIN, INT_MAX, 0xa5 };
	struct fence dst;
	char *d;
	size_t count, i;
	unsigned int da, forced, v;

	fence_alloc(&dst);
	for (forced = 0; forced < 2; forced++)
	for (v = 0; v < nitems(values); v++)
	for (count = 0; count <= IO_LONGEST; count++)
	for (da = 0; da < IO_ALIGNMENTS; da++) {
		io_forced = (int)forced;
		fence_clear(&dst);
		d = fence_place(&dst, count, da);
		memset_io(d, values[v], count);
		for (i = 0; i < count; i++)
			ATF_REQUIRE_MSG((unsigned char)d[i] ==
			    (unsigned char)values[v], "forced %u value %d "
			    "count %zu at +%u byte %zu", forced, values[v],
			    count, da, i);
		ATF_REQUIRE_MSG(fence_untouched_around(&dst, d, count),
		    "forced %u value %d count %zu at +%u: wrote outside the "
		    "region", forced, values[v], count, da);
	}
	fence_free(&dst);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_every_window_edge_byte_for_byte);
	ATF_TP_ADD_TC(tp, weird_every_ram_edge_byte_for_byte);
	ATF_TP_ADD_TC(tp, weird_overlap_against_wide_arithmetic);
	ATF_TP_ADD_TC(tp, weird_an_empty_ram_range_overlaps_nothing);
	ATF_TP_ADD_TC(tp, weird_policy_against_the_table);
	ATF_TP_ADD_TC(tp, weird_the_state_is_read_exactly_once);
	ATF_TP_ADD_TC(tp, weird_ioremap_wc_at_every_edge);
	ATF_TP_ADD_TC(tp, weird_the_windows_are_ordered_and_apart);
	ATF_TP_ADD_TC(tp, weird_bulk_copies_every_alignment_and_count);
	ATF_TP_ADD_TC(tp, weird_bulk_fill_every_alignment_count_and_value);

	return (atf_no_error());
}
