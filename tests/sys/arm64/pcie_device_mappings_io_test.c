/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests of the bulk copies and fills of linux_io.c at every alignment, count
 * and value, and of every access that they make to the I/O side; extract_io.sh
 * takes their code out of linux_io.c.
 */

#include <sys/param.h>
#include <sys/mman.h>

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <atf-c.h>

#include "weird_common.h"

#define	rng_seed(salt)	weird_seed(salt)
#define	below(n)	weird_below(n)

#define	IO_LONGEST		80
#define	IO_ALIGNMENTS		16
#define	IO_CANARY		0xa5
/* The widths of the accesses of the I/O side: a byte, and a 64-bit word. */
#define	IO_BYTE			1
#define	IO_WORD			8

/*
 * Every access that a copy or a fill makes to the I/O side is one of the four
 * raw accessors of linux_io.c; here they log what they are asked for, then
 * do it.  There can be no more of them than bytes.
 */
struct io_access {
	uintptr_t	addr;
	unsigned int	width;
	bool		write;
};
static struct io_access io_log[IO_LONGEST];
static size_t io_nlog;

static void
io_record(const volatile void *addr, unsigned int width, bool write)
{

	if (io_nlog < nitems(io_log)) {
		io_log[io_nlog].addr = (uintptr_t)addr;
		io_log[io_nlog].width = width;
		io_log[io_nlog].write = write;
	}
	io_nlog++;
}

static uint8_t
io_read8(const volatile void *addr)
{

	io_record(addr, IO_BYTE, false);
	return (*(const volatile uint8_t *)addr);
}

static uint64_t
io_read64(const volatile void *addr)
{

	io_record(addr, IO_WORD, false);
	return (*(const volatile uint64_t *)addr);
}

static void
io_write8(uint8_t v, volatile void *addr)
{

	io_record(addr, IO_BYTE, true);
	*(volatile uint8_t *)addr = v;
}

static void
io_write64(uint64_t v, volatile void *addr)
{

	io_record(addr, IO_WORD, true);
	*(volatile uint64_t *)addr = v;
}

#define	__raw_readb(addr)	io_read8(addr)
#define	__raw_readq(addr)	io_read64(addr)
#define	__raw_writeb(v, addr)	io_write8((v), (addr))
#define	__raw_writeq(v, addr)	io_write64((v), (addr))

/*
 * The bulk copies and fills of linux_io.c on arm64, as the kernel has them:
 * extracted whole by extract_io.sh.
 */
static int io_forced;

static int arm64_pcie_device_mappings_active(void);

#define	__io_ar()	do { } while (0)
#define	__io_bw()	do { } while (0)
#define	__io_aw()	do { } while (0)

/* The prototypes of <linux/io.h>, which the kernel file includes. */
void	memcpy_fromio(void *to, const volatile void *from, size_t count);
void	memcpy_toio(volatile void *to, const void *from, size_t count);
void	memset_io(volatile void *to, int c, size_t count);

#include "io_extract.inc"

static int
arm64_pcie_device_mappings_active(void)
{

	return (io_forced);
}

/*
 * A page of memory between two unreadable pages, for a copy or a fill to be
 * done in. A region of any size and of any alignment is placed in it at most
 * fifteen bytes short of the unreadable page after it.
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
 * Every count from nothing to past a few words, every alignment of both sides,
 * with and without the forced mappings: the bytes arrive exactly, and nothing
 * next to them is touched, in the page or past it.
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
	for (da = 0; da < IO_ALIGNMENTS; da++) {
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

/* The kind of bulk operation whose accesses are logged. */
enum io_op {
	IO_OP_FROMIO,	/* memcpy_fromio(): reads of the I/O side */
	IO_OP_TOIO,	/* memcpy_toio(): writes of the I/O side */
	IO_OP_SETIO,	/* memset_io(): writes of the I/O side */
	IO_OP_COUNT
};

/*
 * With the mappings in effect every access to the I/O side is a byte up to the
 * boundary of a word, then aligned words, then bytes: aligned to its own width,
 * in order, with no gap or overlap, and no more than seven bytes at each end.
 * Without them the copies are plain memcpy() and memset(): no raw access.
 */
static void
check_accesses(enum io_op op, int forced, const char *io, size_t count,
    unsigned int align)
{
	const unsigned int tail_bytes_most = IO_WORD - 1;
	uintptr_t cursor = (uintptr_t)io;
	unsigned int bytes = 0;
	size_t i;

	if (!forced) {
		ATF_CHECK_MSG(io_nlog == 0, "op %d count %zu +%u: %zu raw "
		    "accesses without the mappings", op, count, align,
		    io_nlog);
		return;
	}
	ATF_REQUIRE_MSG(io_nlog <= nitems(io_log), "op %d count %zu +%u: %zu "
	    "accesses", op, count, align, io_nlog);
	for (i = 0; i < io_nlog; i++) {
		ATF_CHECK_MSG(io_log[i].width == IO_BYTE ||
		    io_log[i].width == IO_WORD, "op %d count %zu +%u: width "
		    "%u", op, count, align, io_log[i].width);
		ATF_CHECK_MSG(io_log[i].addr % io_log[i].width == 0, "op %d "
		    "count %zu +%u: access %zu of %u bytes at %#jx is not "
		    "aligned", op, count, align, i, io_log[i].width,
		    (uintmax_t)io_log[i].addr);
		ATF_CHECK_MSG(io_log[i].addr == cursor, "op %d count %zu +%u: "
		    "access %zu at %#jx, expected %#jx", op, count, align, i,
		    (uintmax_t)io_log[i].addr, (uintmax_t)cursor);
		ATF_CHECK_MSG(io_log[i].write == (op != IO_OP_FROMIO), "op %d "
		    "access %zu has the wrong direction", op, i);
		cursor += io_log[i].width;
		if (io_log[i].width == IO_BYTE)
			bytes++;
	}
	ATF_CHECK_MSG(cursor == (uintptr_t)io + count, "op %d count %zu +%u: "
	    "the accesses end at %#jx, not at %#jx", op, count, align,
	    (uintmax_t)cursor, (uintmax_t)((uintptr_t)io + count));
	ATF_CHECK_MSG(bytes <= 2 * tail_bytes_most, "op %d count %zu +%u: %u "
	    "byte accesses", op, count, align, bytes);
}

/*
 * Every access that a copy or a fill makes to the I/O side is aligned to its
 * own width and the accesses make up the region exactly, at every count and
 * every alignment of the I/O side, with the mappings and without them.
 */
ATF_TC_WITHOUT_HEAD(aligned_copies_make_only_aligned_accesses);
ATF_TC_BODY(aligned_copies_make_only_aligned_accesses, tc)
{
	struct fence io, cpu;
	char *p, *c;
	size_t count;
	unsigned int align, forced, op;

	fence_alloc(&io);
	fence_alloc(&cpu);
	for (forced = 0; forced < 2; forced++)
	for (op = 0; op < IO_OP_COUNT; op++)
	for (count = 0; count <= IO_LONGEST; count++)
	for (align = 0; align < IO_ALIGNMENTS; align++) {
		io_forced = (int)forced;
		fence_clear(&io);
		fence_clear(&cpu);
		p = fence_place(&io, count, align);
		c = fence_place(&cpu, count, 0);
		io_nlog = 0;
		if (op == IO_OP_FROMIO)
			memcpy_fromio(c, p, count);
		else if (op == IO_OP_TOIO)
			memcpy_toio(p, c, count);
		else
			memset_io(p, 0x5a, count);
		check_accesses(op, (int)forced, p, count, align);
	}
	fence_free(&io);
	fence_free(&cpu);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_bulk_copies_every_alignment_and_count);
	ATF_TP_ADD_TC(tp, weird_bulk_fill_every_alignment_count_and_value);
	ATF_TP_ADD_TC(tp, aligned_copies_make_only_aligned_accesses);
	return (atf_no_error());
}
