/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The first and the second pass over a window: the ids of the two measures of
 * each attribute, their direction, the window that each attribute takes in a
 * run (never the same one, so that both are cold), and the refusal of a BAR
 * with fewer windows than attributes.
 */

#include <string.h>

#include "check.h"
#include "../pciebench.h"

#define	WINDOW_WORDS	64
#define	TEST_LOADS	16
#define	ATTRS		2
/* The rows of the reads: the two attributes, and the one that can write. */
#define	ROWS		(ATTRS + 1)

bool
pci_cfg_read(int fd __unused, const struct pcisel *sel __unused, int reg,
    int width __unused, uint32_t *out)
{

	/* A device that answers, decodes memory, has no capability list. */
	*out = (reg == 0x00) ? 0x1002 : (reg == 0x04) ? 0x0002 : 0;
	return (true);
}

static const struct measure *
find(const struct bench *b, const char *id)
{

	for (size_t i = 0; i < b->nm; i++)
		if (strcmp(b->m[i].id, id) == 0)
			return (&b->m[i]);
	return (NULL);
}

static void
test_window_index(void)
{
	uint64_t nwin = 8;

	for (uint64_t run = 0; run < 40; run++) {
		uint64_t wc = bar_window_index(run, 0, ATTRS, nwin);
		uint64_t uc = bar_window_index(run, 1, ATTRS, nwin);

		CHECK(wc < nwin);
		CHECK(uc < nwin);
		CHECK(wc != uc);
	}
	/* Every window is reached, and the next run takes the next ones. */
	CHECK(bar_window_index(0, 0, ATTRS, nwin) == 0);
	CHECK(bar_window_index(0, 1, ATTRS, nwin) == 1);
	CHECK(bar_window_index(1, 0, ATTRS, nwin) == 2);
	CHECK(bar_window_index(1, 1, ATTRS, nwin) == 3);
	CHECK(bar_window_index(4, 0, ATTRS, nwin) == 0);
	/* With exactly as many windows as attributes, they still differ. */
	CHECK(bar_window_index(7, 0, ATTRS, ATTRS) !=
	    bar_window_index(7, 1, ATTRS, ATTRS));
	/* No window at all is window 0, not a division by zero. */
	CHECK(bar_window_index(3, 1, ATTRS, 0) == 0);
}

/* A window that an earlier run read is not cold: the first pass says so. */
static void
test_windows_run_out(void)
{
	struct bench b;
	uint64_t buf[WINDOW_WORDS];
	const struct measure *first, *second;

	/* Two attributes, two windows: run 0 uses both, run 1 has none left. */
	CHECK(bar_window_fresh(0, 0, ATTRS, 2));
	CHECK(bar_window_fresh(0, 1, ATTRS, 2));
	CHECK(!bar_window_fresh(1, 0, ATTRS, 2));
	CHECK(!bar_window_fresh(1, 1, ATTRS, 2));
	/* Three windows: run 1 gets the third, and its second attribute none. */
	CHECK(bar_window_fresh(1, 0, ATTRS, 3));
	CHECK(!bar_window_fresh(1, 1, ATTRS, 3));
	/* Sixteen windows hold seven runs of two attributes. */
	for (uint64_t run = 0; run < 7; run++)
		for (size_t a = 0; a < ATTRS; a++)
			CHECK(bar_window_fresh(run, a, ATTRS, 16));
	CHECK(!bar_window_fresh(8, 0, ATTRS, 16));
	/* No window is no fresh window. */
	CHECK(!bar_window_fresh(0, 0, ATTRS, 0));

	memset(buf, 0, sizeof(buf));
	bench_init(&b, 1);
	bar_measure_window(&b, "0:13:1:0", 20, "uc", buf, sizeof(buf),
	    TEST_LOADS, false);
	CHECK(b.nm == 3);
	first = find(&b, "bar.pci0:13:1:0.reg20.uc.stream_bw_first");
	second = find(&b, "bar.pci0:13:1:0.reg20.uc.stream_bw_second");
	CHECK(first != NULL && second != NULL);
	if (first != NULL && second != NULL) {
		CHECK(first->nvalues == 0);
		CHECK(first->unavailable == UNAVAILABLE_NOT_COLD);
		CHECK(strstr(first->reason, "not cold") != NULL);
		CHECK(strstr(first->reason, "--runs") != NULL);
		CHECK(second->nvalues == 1);
	}
	bench_free(&b);

	/* A cold run then a reused one: the cold value stays, one run is out. */
	bench_init(&b, 2);
	bar_measure_window(&b, "0:13:1:0", 20, "uc", buf, sizeof(buf),
	    TEST_LOADS, true);
	bar_measure_window(&b, "0:13:1:0", 20, "uc", buf, sizeof(buf),
	    TEST_LOADS, false);
	first = find(&b, "bar.pci0:13:1:0.reg20.uc.stream_bw_first");
	second = find(&b, "bar.pci0:13:1:0.reg20.uc.stream_bw_second");
	CHECK(first != NULL && second != NULL);
	if (first != NULL && second != NULL) {
		CHECK(first->nvalues == 1 && first->nfailed == 1);
		CHECK(second->nvalues == ATTRS && second->nfailed == 0);
	}
	/* Three windows, two attributes: the second run starts fresh and its
	 * second attribute is the first that is not. */
	CHECK(bar_window_fresh(1, 0, ATTRS, 3));
	CHECK(!bar_window_fresh(1, 1, ATTRS, 3));
	bench_free(&b);
}

static void
test_pass_words(void)
{

	CHECK_STR(stream_pass_word(STREAM_PASS_FIRST), "first");
	CHECK_STR(stream_pass_word(STREAM_PASS_SECOND), "second");
	/* A value that is no pass is not called "second". */
	CHECK_STR(stream_pass_word((enum stream_pass)99), "invalid");
	CHECK_STR(stream_pass_word(STREAM_PASS_COUNT), "invalid");
	CHECK(STREAM_PASSES == 2);
	CHECK((int)STREAM_PASS_COUNT == STREAM_PASSES);
	CHECK((int)STREAM_PASS_FIRST == 0);
	CHECK((int)STREAM_PASS_SECOND == 1);
}

static void
test_measure_ids_and_direction(void)
{
	struct bench b;
	uint64_t buf[WINDOW_WORDS];
	const struct measure *first, *second, *rnd;

	memset(buf, 0, sizeof(buf));
	bench_init(&b, 1);
	bar_measure_window(&b, "0:13:1:0", 20, "wc", buf, sizeof(buf),
	    TEST_LOADS, true);
	CHECK(b.nm == 3);
	first = find(&b, "bar.pci0:13:1:0.reg20.wc.stream_bw_first");
	second = find(&b, "bar.pci0:13:1:0.reg20.wc.stream_bw_second");
	rnd = find(&b, "bar.pci0:13:1:0.reg20.wc.random_latency");
	CHECK(first != NULL && second != NULL && rnd != NULL);
	if (first != NULL && second != NULL && rnd != NULL) {
		CHECK(find(&b, "bar.pci0:13:1:0.reg20.wc.stream_bw") == NULL);
		CHECK(first->nvalues == 1 && second->nvalues == 1);
		CHECK(first->direction == DIR_HIGHER_IS_BETTER);
		CHECK(second->direction == DIR_HIGHER_IS_BETTER);
		CHECK(rnd->direction == DIR_LOWER_IS_BETTER);
		CHECK_STR(first->unit, "MiB/s");
		CHECK_STR(second->unit, "MiB/s");
		CHECK(first->role == ROLE_PROBE && second->role == ROLE_PROBE);
	}
	bench_free(&b);
}

/* A BAR of the given number of windows of the span, one display device. */
static void
run_with_windows(struct bench *b, struct devinfo *d, uint64_t windows)
{
	struct options o = { .do_bar = true, .bar_span = sizeof(uint64_t) *
	    WINDOW_WORDS, .rand_loads = TEST_LOADS };

	memset(d, 0, sizeof(*d));
	d->class = 3;
	d->display = true;
	d->nbar = 1;
	d->bar[0] = (struct bar){ .reg = 20, .prefetchable = true,
	    .enabled = true, .length = windows * o.bar_span };
	bench_init(b, 1);
	b->devs.dev = d;
	b->devs.n = 1;
	bar_run(b, -1, &o);
	b->devs.dev = NULL;
	b->devs.n = 0;
}

static void
test_too_few_windows(void)
{
	struct bench b;
	struct devinfo d;
	static const char *const attr[] = { "wc", "uc", "rw" };
	static const char *const kind[] = { "stream_bw_first",
	    "stream_bw_second", "random_latency" };
	char id[MEASURE_ID_MAX];

	run_with_windows(&b, &d, ATTRS - 1);
	CHECK(b.nm == ROWS * 3);
	for (size_t a = 0; a < ROWS; a++) {
		for (size_t k = 0; k < 3; k++) {
			const struct measure *m;

			snprintf(id, sizeof(id), "bar.pci0:0:0:0.reg20.%s.%s",
			    attr[a], kind[k]);
			m = find(&b, id);
			CHECK(m != NULL);
			if (m != NULL) {
				CHECK(m->unavailable == UNAVAILABLE_TOO_SMALL);
				CHECK(strstr(m->reason, "1 window of") != NULL);
				CHECK(strstr(m->reason, "2 attributes") !=
				    NULL);
				CHECK(strstr(m->reason, "--bar-span") != NULL);
			}
		}
	}
	bench_free(&b);
	/* With a window for each attribute the BAR is tried (and the mapping
	 * of the made-up device is refused by the kernel, not by the rule). */
	run_with_windows(&b, &d, ATTRS);
	for (size_t i = 0; i < b.nm; i++) {
		/* The row of a mapping that can write needs a third window. */
		if (strstr(b.m[i].id, ".rw.") != NULL)
			continue;
		CHECK(b.m[i].unavailable != UNAVAILABLE_TOO_SMALL);
	}
	bench_free(&b);
}

int
main(void)
{

	test_window_index();
	test_pass_words();
	test_windows_run_out();
	test_measure_ids_and_direction();
	test_too_few_windows();
	return (CHECK_DONE());
}
