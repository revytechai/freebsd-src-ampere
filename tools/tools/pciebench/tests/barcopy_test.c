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
/* The read-write requests before the copy's: the rw read row and the three writes. */
#define	COPY_REQUEST	5

static bool grant_device;
static int guard_request;	/* the read-write request whose second page faults */

static void
hook(const struct fb_ask *ask, struct fb_give *give)
{

	give->memattr = grant_device ? VM_MEMATTR_DEVICE_BULK :
	    VM_MEMATTR_UNCACHEABLE;
	/* The shape at offset one writes one byte into the second page: fault. */
	if (ask->rw && fb_rw_requests == guard_request) {
		give->ro_off = SPAN * (WINDOWS - 1) + PAGE;
		give->ro_len = PAGE;
	}
}

static void
run(struct bench *b, bool allow, bool device, int guard)
{

	grant_device = device;
	guard_request = guard;
	fb_rw_requests = 0;
	memset(fb_ram, 0, fb_bytes);
	fb_run(b, allow ? "0:13:1:0:20" : NULL, SPAN, WINDOWS);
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
		if (m != NULL)
			CHECK(strstr(m->reason, "erratum case") != NULL);
	}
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
	test_nothing_is_copied_without_the_option();
	return (CHECK_DONE());
}
