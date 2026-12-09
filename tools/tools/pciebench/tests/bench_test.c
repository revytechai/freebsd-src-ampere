/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include "check.h"
#include "../bench.h"

int
main(void)
{
	struct bench b;
	struct sysctl_obs *a, *c;

	bench_init(&b, 3);
	bench_add(&b, "ram.copy", "RAM copy", "MiB/s", ROLE_CONTROL,
	    DIR_HIGHER_IS_BETTER, 10);
	bench_add(&b, "ram.copy", "RAM copy", "MiB/s", ROLE_CONTROL,
	    DIR_HIGHER_IS_BETTER, 12);
	bench_add(&b, "exec.loop", "fork and exec", "execs/s", ROLE_CONTROL,
	    DIR_HIGHER_IS_BETTER, 5);
	CHECK(b.nm == 2);
	CHECK(b.m[0].nvalues == 2);
	CHECK_NEAR(b.m[0].values[1], 12);
	CHECK_STR(b.m[0].unit, "MiB/s");
	CHECK(b.m[0].role == ROLE_CONTROL);
	CHECK(b.m[1].nvalues == 1);

	/* More values than the runs it was told is refused, not wrapped. */
	for (int i = 0; i < RUNS_MAX + 5; i++)
		bench_add(&b, "ram.copy", "RAM copy", "MiB/s", ROLE_CONTROL,
		    DIR_HIGHER_IS_BETTER, i);
	CHECK(b.m[0].nvalues == RUNS_MAX);

	/* A measure that has no value says why. */
	bench_unavailable(&b, "bar.x.wc.stream", "BAR stream",
	    UNAVAILABLE_MAP_REFUSED, "the kernel said EBUSY");
	CHECK(b.nm == 3);
	CHECK(b.m[2].unavailable == UNAVAILABLE_MAP_REFUSED);
	CHECK_STR(b.m[2].reason, "the kernel said EBUSY");
	CHECK(b.m[2].nvalues == 0);
	CHECK_STR(unavailable_word(UNAVAILABLE_MAP_REFUSED), "map refused");
	CHECK_STR(unavailable_word(UNAVAILABLE_NONE), "none");

	/* A sysctl is found again by its name. */
	a = bench_sysctl(&b, "machdep.x.y", SYSCTL_KIND_U64);
	c = bench_sysctl(&b, "machdep.x.y", SYSCTL_KIND_U64);
	CHECK(a == c);
	CHECK(b.nsc == 1);

	CHECK_STR(role_word(ROLE_PROBE), "probe");
	CHECK_STR(direction_word(DIR_LOWER_IS_BETTER), "lower_is_better");
	CHECK_STR(sysctl_kind_word(SYSCTL_KIND_BOOL), "bool");
	bench_free(&b);
	return (CHECK_DONE());
}
