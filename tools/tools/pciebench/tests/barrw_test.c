/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The read-write row: a mapping that can be written through, asked as
 * write-combining and only ever read, measured beside the read-only ones.  The
 * BAR is shared memory (fakebar.h), and the test checks that it is never written.
 */

#include "fakebar.h"

#define	SPAN		8192
#define	WINDOWS_MAX	4

static size_t windows;			/* the windows the BAR has */
static int refuse_rw_with;		/* a read-write request is refused with this */
static int ro_granted, rw_granted;	/* what the kernel says it gave */
static int rw_asked;			/* what the last read-write request asked for */

static void
hook(const struct fb_ask *ask, struct fb_give *give)
{

	give->memattr = ask->rw ? rw_granted : ro_granted;
	if (ask->rw) {
		rw_asked = ask->memattr;
		give->err = refuse_rw_with;
	}
}

static void
reset(size_t nwin)
{

	memset(fb_ram, 0, fb_bytes);
	windows = nwin;
	refuse_rw_with = 0;
	fb_rw_requests = 0;
	rw_asked = -1;
	ro_granted = VM_MEMATTR_UNCACHEABLE;
	rw_granted = VM_MEMATTR_DEVICE_BULK;
}

static bool
all_zero(const unsigned char *p, size_t n)
{

	for (size_t i = 0; i < n; i++)
		if (p[i] != 0)
			return (false);
	return (true);
}

static void
run(struct bench *b)
{

	fb_run(b, NULL, SPAN, windows);
}

/* Every measure of the row of this tag has a value and was never lost. */
static bool
all_rows_have_values(const struct bench *b, const char *tag)
{
	static const char *const id[] = { "stream_bw_first",
	    "stream_bw_second", "random_latency" };
	char name[MEASURE_ID_MAX];

	for (size_t i = 0; i < nitems(id); i++) {
		const struct measure *m;

		snprintf(name, sizeof(name), "bar.pci0:13:1:0.reg20.%s.%s", tag,
		    id[i]);
		m = fb_find(b, name);
		if (m == NULL || m->nvalues != 1 || m->nfailed != 0 ||
		    m->unavailable != UNAVAILABLE_NONE)
			return (false);
	}
	return (true);
}

static const struct mapping *
find_map(const struct bench *b, const char *asked, enum map_access access)
{

	for (size_t i = 0; i < b->nmap; i++)
		if (strcmp(b->map[i].asked, asked) == 0 &&
		    b->map[i].access == access)
			return (&b->map[i]);
	return (NULL);
}

static void
test_the_rw_row_is_measured_and_never_written(void)
{
	struct bench b;

	reset(WINDOWS_MAX);
	bench_init(&b, 1);
	run(&b);
	CHECK(all_rows_have_values(&b, "rw"));
	CHECK(all_rows_have_values(&b, "wc"));
	CHECK(all_rows_have_values(&b, "uc"));
	CHECK(fb_rw_requests == 1);
	/* The row asks for write-combining, as a program that maps VRAM does. */
	CHECK(rw_asked == VM_MEMATTR_WRITE_COMBINING);
	/* The memory was handed out writable and is as it was. */
	CHECK(all_zero(fb_ram, fb_bytes));
	bench_free(&b);
}

static void
test_each_mapping_says_its_access_and_what_it_got(void)
{
	struct bench b;
	const struct mapping *m;

	reset(WINDOWS_MAX);
	bench_init(&b, 1);
	run(&b);
	CHECK(b.nmap == 3);
	m = find_map(&b, "write-combining", MAP_ACCESS_READ_ONLY);
	CHECK(m != NULL && m->granted_value == VM_MEMATTR_UNCACHEABLE);
	m = find_map(&b, "uncacheable", MAP_ACCESS_READ_ONLY);
	CHECK(m != NULL && m->granted_value == VM_MEMATTR_UNCACHEABLE);
	m = find_map(&b, "write-combining", MAP_ACCESS_READ_WRITE);
	CHECK(m != NULL && m->granted_value == VM_MEMATTR_DEVICE_BULK);
	CHECK(m != NULL && m->asked_value == VM_MEMATTR_WRITE_COMBINING);
	if (m != NULL)
		CHECK_STR(m->granted, "device-nGnRE-bulk");
	CHECK_STR(map_access_word(MAP_ACCESS_READ_ONLY), "read-only");
	CHECK_STR(map_access_word(MAP_ACCESS_READ_WRITE), "read-write");
	CHECK_STR(map_access_word(MAP_ACCESS_COUNT), "invalid");
	bench_free(&b);
}

/* A kernel that refuses the read-write mapping costs the row, not the others. */
static void
test_a_refused_rw_mapping_leaves_the_others(void)
{
	struct bench b;
	const struct measure *m;

	reset(WINDOWS_MAX);
	refuse_rw_with = EBUSY;
	bench_init(&b, 1);
	run(&b);
	m = fb_find(&b, "bar.pci0:13:1:0.reg20.rw.stream_bw_first");
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_MAP_REFUSED);
	if (m != NULL) {
		CHECK(strstr(m->reason, "PCIOCBARMMAP") != NULL);
		CHECK(strstr(m->reason, "written through") != NULL);
	}
	/* The others are measured, and not marked as lost. */
	CHECK(all_rows_have_values(&b, "wc"));
	CHECK(all_rows_have_values(&b, "uc"));
	CHECK(find_map(&b, "write-combining", MAP_ACCESS_READ_WRITE) == NULL);
	bench_free(&b);
}

/* Two windows are enough for the two read-only rows; the third row has none. */
static void
test_a_bar_with_two_windows_keeps_its_two_rows(void)
{
	struct bench b;
	const struct measure *m;

	reset(2);
	bench_init(&b, 1);
	run(&b);
	CHECK(all_rows_have_values(&b, "wc"));
	CHECK(all_rows_have_values(&b, "uc"));
	m = fb_find(&b, "bar.pci0:13:1:0.reg20.rw.stream_bw_first");
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_TOO_SMALL);
	if (m != NULL)
		CHECK(strstr(m->reason, "third") != NULL);
	CHECK(fb_rw_requests == 0);
	bench_free(&b);
}

/* The boundary: with exactly three windows all three rows are measured. */
static void
test_a_bar_with_exactly_three_windows_measures_all_three(void)
{
	struct bench b;

	reset(3);
	bench_init(&b, 1);
	run(&b);
	CHECK(all_rows_have_values(&b, "wc"));
	CHECK(all_rows_have_values(&b, "uc"));
	CHECK(all_rows_have_values(&b, "rw"));
	CHECK(fb_rw_requests == 1);
	bench_free(&b);
}

/* The three rows never read one window: each of the three is cold. */
static void
test_the_three_rows_take_windows_of_their_own(void)
{
	size_t width = 3;

	for (uint64_t run_no = 0; run_no < 4; run_no++)
		for (size_t a = 0; a < width; a++)
			for (size_t c = a + 1; c < width; c++)
				CHECK(bar_window_index(run_no, a, width, 16) !=
				    bar_window_index(run_no, c, width, 16));
}

int
main(void)
{

	if (!fb_setup(SPAN * WINDOWS_MAX))
		return (FB_EXIT_SETUP);
	fb_hook = hook;
	test_the_rw_row_is_measured_and_never_written();
	test_each_mapping_says_its_access_and_what_it_got();
	test_a_refused_rw_mapping_leaves_the_others();
	test_a_bar_with_two_windows_keeps_its_two_rows();
	test_a_bar_with_exactly_three_windows_measures_all_three();
	test_the_three_rows_take_windows_of_their_own();
	return (CHECK_DONE());
}
