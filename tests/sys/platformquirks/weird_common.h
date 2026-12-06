/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the adversarial tests share: a seeded generator whose seed is
 * printed, a fixed default seed, and a buffer that ends exactly at a page
 * that cannot be read, so that a read or a write one byte past the end of
 * a field is a fault.
 *
 * PLATFORM_QUIRKS_TEST_SEED=<number> in the environment replays another
 * seed.
 */

#ifndef	_WEIRD_COMMON_H_
#define	_WEIRD_COMMON_H_

#include <sys/param.h>
#include <sys/mman.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <atf-c.h>

/* The size of a random run, and the bit that makes a letter lower case. */
#define	RANDOM_CASES	20000
#define	CASE_BIT	0x20

#define	WEIRD_SEED_ENV		"PLATFORM_QUIRKS_TEST_SEED"
#define	WEIRD_SEED_DEFAULT	0x9e3779b97f4a7c15ULL
#define	WEIRD_RNG_MULTIPLIER	0x2545f4914f6cdd1dULL
#define	WEIRD_RNG_SHIFT_A	12
#define	WEIRD_RNG_SHIFT_B	25
#define	WEIRD_RNG_SHIFT_C	27
#define	WEIRD_RNG_HIGH_SHIFT	32
#define	WEIRD_BYTE_VALUES	256
#define	WEIRD_CANARY		0xa5

/* Each test file uses some of the helpers below, and none uses all. */
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"

static uint64_t weird_state;
static uint64_t weird_seed_used;

static void
weird_seed(uint64_t salt)
{
	const char *s;

	s = getenv(WEIRD_SEED_ENV);
	weird_seed_used = (s != NULL && *s != '\0') ? strtoull(s, NULL, 0) :
	    WEIRD_SEED_DEFAULT;
	if (weird_seed_used == 0)
		weird_seed_used = WEIRD_SEED_DEFAULT;
	weird_state = weird_seed_used + salt * WEIRD_RNG_MULTIPLIER;
	if (weird_state == 0)
		weird_state = WEIRD_SEED_DEFAULT;
	printf("seed: 0x%jx\n", (uintmax_t)weird_seed_used);
}

static uint64_t
weird_next_in(uint64_t *state)
{

	*state ^= *state >> WEIRD_RNG_SHIFT_A;
	*state ^= *state << WEIRD_RNG_SHIFT_B;
	*state ^= *state >> WEIRD_RNG_SHIFT_C;
	return (*state * WEIRD_RNG_MULTIPLIER);
}

static uint64_t
weird_next(void)
{

	return (weird_next_in(&weird_state));
}

static uint32_t
weird_u32(void)
{

	return ((uint32_t)(weird_next() >> WEIRD_RNG_HIGH_SHIFT));
}

/* A number in [0, n). */
static uint32_t
weird_below(uint32_t n)
{

	return (weird_u32() % n);
}

/*
 * A region of "len" bytes that ends exactly where an unreadable page
 * starts.  The bytes before it, in the same page, are readable.
 */
struct weird_guard {
	char	*map;
	size_t	maplen;
	char	*ptr;
};

static void
weird_guard_alloc(struct weird_guard *g, size_t len)
{
	long page;
	size_t body;

	page = sysconf(_SC_PAGESIZE);
	ATF_REQUIRE(page > 0);
	body = ((len + (size_t)page - 1) / (size_t)page + 1) * (size_t)page;
	g->maplen = body + (size_t)page;
	g->map = mmap(NULL, g->maplen, PROT_READ | PROT_WRITE,
	    MAP_ANON | MAP_PRIVATE, -1, 0);
	ATF_REQUIRE(g->map != MAP_FAILED);
	ATF_REQUIRE_EQ(mprotect(g->map + body, (size_t)page, PROT_NONE), 0);
	g->ptr = g->map + body - len;
}

static void
weird_guard_free(struct weird_guard *g)
{

	ATF_REQUIRE_EQ(munmap(g->map, g->maplen), 0);
}

#endif	/* _WEIRD_COMMON_H_ */
