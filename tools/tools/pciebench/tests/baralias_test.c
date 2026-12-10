/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The alias check of the write test: after the stores, a second, read-only
 * mapping of the same window must hold what was written.  The read-only mapping
 * that follows the stores is made to be the same memory, another memory (a stale
 * alias), a refusal, or a fault, and the measure says which.
 */

#include "fakebar.h"
#include "../shared/writepat.h"

#define	SPAN		8192
#define	WINDOWS		4
/* The read-only requests before the alias: the wc and the uc read rows. */
#define	READ_ROW_REQUESTS	2

enum alias_mode {
	ALIAS_SAME,		/* the same memory */
	ALIAS_SHORT,		/* a mapping that does not hold the window */
	ALIAS_STALE,		/* other memory: it holds nothing that was written */
	ALIAS_REFUSED,
	ALIAS_FAULTS,		/* the mapping cannot be read */
};

static int stale_file;
static enum alias_mode mode;

static void
hook(const struct fb_ask *ask, struct fb_give *give)
{

	if (ask->rw || fb_ro_requests <= READ_ROW_REQUESTS)
		return;
	switch (mode) {
	case ALIAS_REFUSED:
		give->err = EBUSY;
		break;
	case ALIAS_STALE:
		give->file = stale_file;
		break;
	case ALIAS_SHORT:
		give->map_length = SPAN;
		break;
	case ALIAS_FAULTS:
		give->prot = PROT_NONE;
		break;
	default:
		break;
	}
}

static void
run(struct bench *b, enum alias_mode m)
{

	mode = m;
	fb_ro_requests = 0;
	memset(fb_ram, 0, fb_bytes);
	fb_run(b, "0:13:1:0:20", SPAN, WINDOWS);
}

/* The alias id of each attribute that was written through. */
static const char *const alias_id[] = {
	"bar.pci0:13:1:0.reg20.dev.alias_readback_matches",
	"bar.pci0:13:1:0.reg20.wc.alias_readback_matches",
	"bar.pci0:13:1:0.reg20.uc.alias_readback_matches",
};

static void
test_the_same_memory_matches(void)
{
	struct bench b;

	bench_init(&b, 1);
	run(&b, ALIAS_SAME);
	for (size_t i = 0; i < nitems(alias_id); i++) {
		const struct measure *m = fb_find(&b, alias_id[i]);

		CHECK(m != NULL);
		if (m == NULL)
			continue;
		CHECK(m->nvalues == 1 && m->values[0] == 1.0);
		CHECK_STR(m->unit, "flag");
		CHECK(m->direction == DIR_HIGHER_IS_BETTER);
		CHECK(m->role == ROLE_CONTROL);
	}
	bench_free(&b);
}

/* An alias that reads other memory than was written is a mismatch, not a pass. */
static void
test_a_stale_alias_is_a_mismatch(void)
{
	struct bench b;
	const struct measure *m;

	bench_init(&b, 1);
	run(&b, ALIAS_STALE);
	m = fb_find(&b, alias_id[0]);
	CHECK(m != NULL && m->nvalues == 1 && m->values[0] == 0.0);
	bench_free(&b);
}

/*
 * A stale alias that holds the pattern of the test, as an earlier run left it, is
 * not the memory that was written: the pattern of each mapping is its own.
 */
static void
test_a_stale_alias_with_the_fixed_pattern_is_a_mismatch(void)
{
	struct bench b;
	const struct measure *m;
	uint64_t *stale = mmap(NULL, fb_bytes, PROT_READ | PROT_WRITE,
	    MAP_SHARED, stale_file, 0);

	CHECK(stale != MAP_FAILED);
	for (size_t i = 0; i < fb_bytes / WRITE_BYTES_8; i++)
		stale[i] = write_pattern(i, WRITE_PATTERN_SEED_16);
	bench_init(&b, 1);
	run(&b, ALIAS_STALE);
	for (size_t a = 0; a < nitems(alias_id); a++) {
		m = fb_find(&b, alias_id[a]);
		CHECK(m != NULL && m->nvalues == 1 && m->values[0] == 0.0);
	}
	memset(stale, 0, fb_bytes);
	munmap(stale, fb_bytes);
	bench_free(&b);
}

/* A mapping too short to hold the window is not read past its end. */
static void
test_a_short_alias_is_not_read_past_its_end(void)
{
	struct bench b;
	const struct measure *m;

	bench_init(&b, 1);
	run(&b, ALIAS_SHORT);
	m = fb_find(&b, alias_id[0]);
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_MAP_REFUSED);
	if (m != NULL) {
		CHECK(strstr(m->reason, "does not hold the last window") !=
		    NULL);
		CHECK(strstr(m->reason, "stand") != NULL);
	}
	bench_free(&b);
}

static void
test_a_refused_alias_says_so(void)
{
	struct bench b;
	const struct measure *m;

	bench_init(&b, 1);
	run(&b, ALIAS_REFUSED);
	m = fb_find(&b, alias_id[0]);
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_MAP_REFUSED);
	if (m != NULL)
		CHECK(strstr(m->reason, "PCIOCBARMMAP (read-only)") != NULL);
	if (m != NULL)
		CHECK(strstr(m->reason, "stand") != NULL);
	/* The stores themselves were measured: the alias is a check beside them. */
	m = fb_find(&b, "bar.pci0:13:1:0.reg20.dev.write_bw_16");
	CHECK(m != NULL && m->nvalues == 1);
	bench_free(&b);
}

static void
test_a_load_that_faults_is_a_result(void)
{
	struct bench b;
	const struct measure *m;

	bench_init(&b, 1);
	run(&b, ALIAS_FAULTS);
	m = fb_find(&b, alias_id[0]);
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_FAULTED);
	if (m != NULL)
		CHECK(strstr(m->reason, "faulted at address") != NULL);
	bench_free(&b);
}

int
main(void)
{

	if (!fb_setup(SPAN * WINDOWS))
		return (FB_EXIT_SETUP);
	stale_file = shm_open(SHM_ANON, O_RDWR, 0600);
	if (stale_file < 0 || ftruncate(stale_file, (off_t)fb_bytes) != 0)
		return (FB_EXIT_SETUP);
	fb_hook = hook;
	test_the_same_memory_matches();
	test_a_stale_alias_is_a_mismatch();
	test_a_stale_alias_with_the_fixed_pattern_is_a_mismatch();
	test_a_short_alias_is_not_read_past_its_end();
	test_a_refused_alias_says_so();
	test_a_load_that_faults_is_a_result();
	return (CHECK_DONE());
}
