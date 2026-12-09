/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include "check.h"
#include "../shared/stream.h"

/* The sum that the loop must give, by the plain rule: add, xor, add, xor. */
static uint64_t
oracle(const uint64_t *p, size_t words)
{
	uint64_t s = 0;

	for (size_t i = 0; i + STREAM_UNROLL <= words; i++) {
		if (i % STREAM_UNROLL != 0)
			continue;
		for (size_t k = 0; k < STREAM_UNROLL; k++)
			s = (k % 2 == 0) ? s + p[i + k] : s ^ p[i + k];
	}
	return (s);
}

int
main(void)
{
	uint64_t buf[64];

	for (size_t i = 0; i < 64; i++)
		buf[i] = 0x9e3779b97f4a7c15ULL * (i + 1);
	CHECK(stream_sum(buf, 64) == oracle(buf, 64));
	CHECK(stream_sum(buf, 8) == oracle(buf, 8));
	/* A tail shorter than one unrolled step is not read. */
	CHECK(stream_sum(buf, 13) == oracle(buf, 8));
	CHECK(stream_sum(buf, 7) == 0);
	CHECK(stream_sum(buf, 0) == 0);
	return (CHECK_DONE());
}
