/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The stores of the write test as functions of their own, so that
 * write_asm_test.sh can read what they compile to.  Not part of any program.
 */

#include "../shared/writepat.h"

void	probe_stores_8(volatile uint64_t *p, uint64_t words, uint64_t seed);
void	probe_stores_16(volatile __uint128_t *p, uint64_t pairs,
	    uint64_t seed);

void
probe_stores_8(volatile uint64_t *p, uint64_t words, uint64_t seed)
{

	write_stores_8(p, words, seed);
}

void
probe_stores_16(volatile __uint128_t *p, uint64_t pairs, uint64_t seed)
{

	write_stores_16(p, pairs, seed);
}
