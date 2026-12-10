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
	CHECK(b.dropped == 7);

	/* A run that fails after others gave values is counted. */
	bench_unavailable(&b, "exec.loop", "fork and exec", UNAVAILABLE_ERROR,
	    "fork failed");
	CHECK(b.m[1].nvalues == 1);
	CHECK(b.m[1].nfailed == 1);
	CHECK_NEAR(b.m[1].values[0], 5);

	/* A rate over a time that did not advance is no measurement. */
	bench_add_rate(&b, "rate.ok", "A rate", "MiB/s", ROLE_PROBE, 10.0, 5,
	    1000000005);
	bench_add_rate(&b, "rate.none", "A rate", "MiB/s", ROLE_PROBE, 10.0, 7,
	    7);
	bench_add_rate(&b, "rate.back", "A rate", "MiB/s", ROLE_PROBE, 10.0, 9,
	    7);
	CHECK_NEAR(b.m[2].values[0], 10.0);
	CHECK(b.m[3].nvalues == 0);
	CHECK(b.m[3].unavailable == UNAVAILABLE_ERROR);
	CHECK(b.m[4].nvalues == 0);

	/* A failure before the first value is counted too, and a value
	 * that follows it leaves the measure available. */
	bench_unavailable(&b, "late", "Late", UNAVAILABLE_MAP_REFUSED, "busy");
	bench_unavailable(&b, "late", "Late", UNAVAILABLE_MAP_REFUSED, "busy");
	bench_add(&b, "late", "Late", "ns", ROLE_PROBE, DIR_LOWER_IS_BETTER, 3);
	CHECK(b.m[5].nfailed == 2);
	CHECK(b.m[5].unavailable == UNAVAILABLE_NONE);
	CHECK(b.m[5].nvalues == 1);

	/* A measure that has no value says why. */
	bench_unavailable(&b, "bar.x.wc.stream", "BAR stream",
	    UNAVAILABLE_MAP_REFUSED, "the kernel said EBUSY");
	CHECK(b.nm == 7);
	CHECK(b.m[6].nfailed == 1);
	CHECK(b.m[6].unavailable == UNAVAILABLE_MAP_REFUSED);
	CHECK_STR(b.m[6].reason, "the kernel said EBUSY");
	CHECK(b.m[6].nvalues == 0);
	CHECK_STR(unavailable_word(UNAVAILABLE_MAP_REFUSED), "map refused");
	CHECK_STR(unavailable_word(UNAVAILABLE_NONE), "none");
	CHECK_STR(unavailable_word(UNAVAILABLE_NOT_COLD), "not cold");
	CHECK_STR(unavailable_word(UNAVAILABLE_NOT_WRITABLE), "not writable");
	CHECK_STR(unavailable_word(UNAVAILABLE_FAULTED), "faulted");
	CHECK_STR(unavailable_word(UNAVAILABLE_COUNT - 1), "faulted");

	/* A sysctl is found again by its name. */
	a = bench_sysctl(&b, "machdep.x.y", SYSCTL_KIND_U64);
	c = bench_sysctl(&b, "machdep.x.y", SYSCTL_KIND_U64);
	CHECK(a == c);
	CHECK(b.nsc == 1);

	/* A mapping whose access is no access is not kept, and is counted. */
	{
		struct mapping m;
		size_t dropped = b.dropped;

		memset(&m, 0, sizeof(m));
		m.access = MAP_ACCESS_COUNT;
		bench_add_mapping(&b, &m);
		CHECK(b.nmap == 0);
		CHECK(b.dropped == dropped + 1);
		m.access = MAP_ACCESS_READ_WRITE;
		bench_add_mapping(&b, &m);
		CHECK(b.nmap == 1);
	}

	CHECK_STR(role_word(ROLE_PROBE), "probe");
	CHECK_STR(direction_word(DIR_LOWER_IS_BETTER), "lower_is_better");
	CHECK_STR(sysctl_kind_word(SYSCTL_KIND_BOOL), "bool");
	bench_free(&b);
	return (CHECK_DONE());
}
