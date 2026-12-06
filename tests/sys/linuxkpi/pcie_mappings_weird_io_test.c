/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the I/O side of the forced device mappings: the mapping at
 * every edge, and the bulk copies and fills at every alignment, count and
 * value, which are taken out of <linux/io.h> by extract_io.sh.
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

	ATF_TP_ADD_TC(tp, weird_ioremap_wc_at_every_edge);
	ATF_TP_ADD_TC(tp, weird_bulk_copies_every_alignment_and_count);
	ATF_TP_ADD_TC(tp, weird_bulk_fill_every_alignment_count_and_value);
	return (atf_no_error());
}
