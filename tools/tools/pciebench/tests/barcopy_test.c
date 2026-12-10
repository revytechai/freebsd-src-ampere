/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The copies of the C library into a window, under --allow-write: a rate for
 * each shape that goes through, a fault with its address for each that does
 * not, nothing at all through a mapping that is not Device, and nothing outside
 * the last window.
 */

#include "fakebar.h"

#define	SPAN		16384
#define	WINDOWS		4
#define	PAGE		4096
/* The byte that the copies of the tool copy. */
#define	COPY_FILL_BYTE	0xa5
/* The read-write requests before the copy's: the rw read row and the three writes. */
#define	COPY_REQUEST	5

static bool grant_device;
static unsigned char before_copy;	/* the byte after the shape of offset one */
static int guard_request;	/* the read-write request whose second page faults */
static int copy_errno;		/* the copy's request is refused with this */
static bool copy_short;		/* the copy's mapping is shorter than the window */

static void
hook(const struct fb_ask *ask, struct fb_give *give)
{

	give->memattr = grant_device ? FB_ATTR_DEVICE : FB_ATTR_NORMAL;
	if (ask->rw && fb_rw_requests == COPY_REQUEST) {
		before_copy = fb_ram[SPAN * (WINDOWS - 1) + PAGE + 1];
		give->err = copy_errno;
		if (copy_short)
			give->map_length = SPAN;
	}
	/* The shape at offset one writes one byte into the second page: fault. */
	if (ask->rw && fb_rw_requests == guard_request) {
		give->ro_off = SPAN * (WINDOWS - 1) + PAGE;
		give->ro_len = PAGE;
	}
}

static void
run_span(struct bench *b, bool allow, bool device, int guard, uint64_t span)
{

	grant_device = device;
	guard_request = guard;
	copy_errno = 0;
	copy_short = false;
	fb_rw_requests = 0;
	memset(fb_ram, 0, fb_bytes);
	fb_run(b, allow ? "0:13:1:0:20" : NULL, span, fb_bytes / span);
}

static void
run(struct bench *b, bool allow, bool device, int guard)
{

	run_span(b, allow, device, guard, SPAN);
}

static const char *const copy_id[] = {
	"bar.pci0:13:1:0.reg20.rw.libc_memcpy_aligned_kibps",
	"bar.pci0:13:1:0.reg20.rw.libc_memcpy_offset1_kibps",
	"bar.pci0:13:1:0.reg20.rw.libc_memset_kibps",
};

/* Every shape went through: a rate each, in KiB per second, higher is better. */
static void
test_a_mapping_that_serves_every_shape_has_three_rates(void)
{
	struct bench b;

	bench_init(&b, 1);
	run(&b, true, true, 0);
	for (size_t i = 0; i < nitems(copy_id); i++) {
		const struct measure *m = fb_find(&b, copy_id[i]);

		CHECK(m != NULL);
		if (m == NULL)
			continue;
		CHECK(m->nvalues == 1 && m->values[0] > 0);
		CHECK_STR(m->unit, "KiB/s");
		CHECK(m->direction == DIR_HIGHER_IS_BETTER);
	}
	/* The first windows were not touched, only the last one. */
	for (size_t i = 0; i < SPAN * (WINDOWS - 1); i++)
		if (fb_ram[i] != 0)
			CHECK(false);
	bench_free(&b);
}

/* A shape that faults is a fault with an address, and the others still count. */
static void
test_a_shape_that_faults_says_where(void)
{
	struct bench b;
	const struct measure *m;

	bench_init(&b, 1);
	run(&b, true, true, COPY_REQUEST);
	/* The copy at offset one reaches into the second page, which is read-only. */
	m = fb_find(&b, copy_id[1]);
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_FAULTED &&
	    m->nvalues == 0);
	if (m != NULL)
		CHECK(strstr(m->reason, "faulted at address") != NULL);
	/* The shapes that stay in the first page are timed. */
	m = fb_find(&b, copy_id[0]);
	CHECK(m != NULL && m->nvalues == 1);
	m = fb_find(&b, copy_id[2]);
	CHECK(m != NULL && m->nvalues == 1);
	bench_free(&b);
}

/* Through a mapping that is not Device nothing is copied, and the measure says so. */
static void
test_a_normal_mapping_is_never_copied_into(void)
{
	struct bench b;

	bench_init(&b, 1);
	run(&b, true, false, 0);
	for (size_t i = 0; i < nitems(copy_id); i++) {
		const struct measure *m = fb_find(&b, copy_id[i]);

		CHECK(m != NULL && m->unavailable == UNAVAILABLE_NOT_WRITABLE);
		if (m != NULL) {
			CHECK(strstr(m->reason, "erratum case") != NULL);
			/* It says what the kernel gave, and that the stores stand. */
			CHECK(strstr(m->reason, memattr_name(FB_ATTR_NORMAL)) !=
			    NULL);
			CHECK(strstr(m->reason, "stand") != NULL);
		}
	}
	bench_free(&b);
}

/* A window too small for the shapes is said so, and is not blamed on the attribute. */
static void
test_a_window_that_is_too_small_is_not_blamed_on_the_attribute(void)
{
	struct bench b;
	const struct measure *m;

	bench_init(&b, 1);
	run_span(&b, true, true, 0, PAGE);
	m = fb_find(&b, copy_id[0]);
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_TOO_SMALL);
	if (m != NULL) {
		CHECK(strstr(m->reason, "--bar-span") != NULL);
		CHECK(strstr(m->reason, "erratum") == NULL);
	}
	bench_free(&b);
}

/* A refused mapping says that the stores stand, and what to do about EPERM. */
static void
test_a_refused_copy_mapping_says_the_stores_stand(void)
{
	struct bench b;
	const struct measure *m;

	for (int pass = 0; pass < 2; pass++) {
		bench_init(&b, 1);
		grant_device = true;
		guard_request = 0;
		copy_short = false;
		copy_errno = pass == 0 ? EPERM : EBUSY;
		memset(fb_ram, 0, fb_bytes);
		fb_rw_requests = 0;
		fb_run(&b, "0:13:1:0:20", SPAN, WINDOWS);
		m = fb_find(&b, copy_id[0]);
		CHECK(m != NULL && m->unavailable == UNAVAILABLE_MAP_REFUSED);
		if (m != NULL) {
			CHECK(strstr(m->reason, "stand") != NULL);
			CHECK((strstr(m->reason, "run as root") != NULL) ==
			    (pass == 0));
		}
		/* The stores of the write test were measured all the same. */
		m = fb_find(&b, "bar.pci0:13:1:0.reg20.dev.write_bw_16");
		CHECK(m != NULL && m->nvalues == 1);
		bench_free(&b);
	}
}

/* A mapping that is too short for the window is not copied into. */
static void
test_a_mapping_that_does_not_hold_the_window_is_not_copied_into(void)
{
	struct bench b;
	const struct measure *m;

	bench_init(&b, 1);
	grant_device = true;
	guard_request = 0;
	copy_errno = 0;
	copy_short = true;
	memset(fb_ram, 0, fb_bytes);
	fb_rw_requests = 0;
	fb_run(&b, "0:13:1:0:20", SPAN, WINDOWS);
	copy_short = false;
	m = fb_find(&b, copy_id[0]);
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_MAP_REFUSED);
	if (m != NULL)
		CHECK(strstr(m->reason, "does not hold the last window") != NULL);
	bench_free(&b);
}

/* The copy at offset one moves one page, and nothing past it. */
static void
test_the_offset_one_copy_moves_one_page(void)
{
	struct bench b;
	const unsigned char *w = fb_ram + SPAN * (WINDOWS - 1);

	bench_init(&b, 1);
	run(&b, true, true, 0);
	/* The fill of zeros that follows takes the first page back, so what is
	 * left of the copy at offset one is the byte after that page: the last
	 * byte of a page that began at offset one, and not the one after it. */
	CHECK(w[PAGE] == COPY_FILL_BYTE);
	CHECK(w[PAGE + 1] == before_copy);
	bench_free(&b);
}

/* Without --allow-write no copy is made, and the measures are not even there. */
static void
test_nothing_is_copied_without_the_option(void)
{
	struct bench b;

	bench_init(&b, 1);
	run(&b, false, true, 0);
	for (size_t i = 0; i < nitems(copy_id); i++)
		CHECK(fb_find(&b, copy_id[i]) == NULL);
	for (size_t i = 0; i < fb_bytes; i++)
		if (fb_ram[i] != 0)
			CHECK(false);
	bench_free(&b);
}

int
main(void)
{

	if (!fb_setup(SPAN * WINDOWS))
		return (FB_EXIT_SETUP);
	fb_hook = hook;
	test_a_mapping_that_serves_every_shape_has_three_rates();
	test_a_shape_that_faults_says_where();
	test_a_normal_mapping_is_never_copied_into();
	test_a_window_that_is_too_small_is_not_blamed_on_the_attribute();
	test_the_offset_one_copy_moves_one_page();
	test_a_refused_copy_mapping_says_the_stores_stand();
	test_a_mapping_that_does_not_hold_the_window_is_not_copied_into();
	test_nothing_is_copied_without_the_option();
	return (CHECK_DONE());
}
