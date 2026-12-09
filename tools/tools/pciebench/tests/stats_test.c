/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include "check.h"
#include "../stats.h"

int
main(void)
{
	struct stats s;
	double odd[] = { 5, 1, 9, 3, 7 };
	double even[] = { 4, 1, 3, 2 };
	double one[] = { 42 };
	double same[] = { 2, 2, 2 };

	stats_summarize(odd, 5, &s);
	CHECK(s.n == 5);
	CHECK_NEAR(s.median, 5);
	CHECK_NEAR(s.min, 1);
	CHECK_NEAR(s.max, 9);
	CHECK_NEAR(s.spread, 8);
	/* The input is not reordered. */
	CHECK_NEAR(odd[0], 5);
	CHECK_NEAR(odd[4], 7);

	stats_summarize(even, 4, &s);
	CHECK_NEAR(s.median, 2.5);
	CHECK_NEAR(s.spread, 3);

	stats_summarize(one, 1, &s);
	CHECK_NEAR(s.median, 42);
	CHECK_NEAR(s.spread, 0);

	stats_summarize(same, 3, &s);
	CHECK_NEAR(s.median, 2);
	CHECK_NEAR(s.spread, 0);

	stats_summarize(NULL, 0, &s);
	CHECK(s.n == 0);
	CHECK_NEAR(s.median, 0);
	CHECK_NEAR(s.min, 0);
	CHECK_NEAR(s.max, 0);
	CHECK_NEAR(s.spread, 0);
	return (CHECK_DONE());
}
