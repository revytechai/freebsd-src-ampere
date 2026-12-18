/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the adversarial tests share: a seeded generator whose seed is printed, a
 * fixed default seed, and a buffer that ends exactly at a page that cannot be
 * read, so that a read or a write one byte past the end of a field is a fault.
 */

#ifndef	_WEIRD_COMMON_H_
#define	_WEIRD_COMMON_H_

#include <sys/param.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <atf-c.h>

#define	WEIRD_SEED_ENV		"ARM64_TEST_SEED"
#define	WEIRD_SEED_DEFAULT	0x9e3779b97f4a7c15ULL
#define	WEIRD_RNG_MULTIPLIER	0x2545f4914f6cdd1dULL
#define	WEIRD_RNG_SHIFT_A	12
#define	WEIRD_RNG_SHIFT_B	25
#define	WEIRD_RNG_SHIFT_C	27
#define	WEIRD_RNG_HIGH_SHIFT	32

static uint64_t weird_state __unused;
static uint64_t weird_seed_used __unused;

static __inline void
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

static __inline uint64_t
weird_next_in(uint64_t *state)
{

	*state ^= *state >> WEIRD_RNG_SHIFT_A;
	*state ^= *state << WEIRD_RNG_SHIFT_B;
	*state ^= *state >> WEIRD_RNG_SHIFT_C;
	return (*state * WEIRD_RNG_MULTIPLIER);
}

static __inline uint64_t
weird_next(void)
{

	return (weird_next_in(&weird_state));
}

static __inline uint32_t
weird_u32(void)
{

	return ((uint32_t)(weird_next() >> WEIRD_RNG_HIGH_SHIFT));
}

/* A number in [0, n). */
static __inline uint32_t
weird_below(uint32_t n)
{

	return (weird_u32() % n);
}

#endif	/* _WEIRD_COMMON_H_ */
