/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for how the ranges that a driver keeps are read while they are
 * changed (pcie_kept_ranges.h): the decision of a pass, a machine that is
 * stopped, a pass that is read again, and readers against a writer, with the
 * passes that were made again counted.
 */

#include <sys/param.h>

#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <atf-c.h>

#include "pcie_device_mappings.h"
#include "pcie_kept_ranges.h"

#define	PAGE		((uint64_t)PAGE_SIZE)
/* A range that stays kept, one that never is, and one that is churned. */
#define	STAY_PA		UINT64_C(0x200000000)
#define	NEVER_PA	UINT64_C(0x300000000)
#define	CHURN_PA	UINT64_C(0x400000000)

static struct arm64_pcie_kept kept;

/*
 * The decision of a pass, with no table and no thread: a pass stands when its
 * sequence number is even and the same before and after; one that does not is
 * read again unless the machine is stopped, then it gives up, and a pass that
 * stands is done whether or not the machine is stopped.
 */
ATF_TC_WITHOUT_HEAD(pass_decision_is_a_table);
ATF_TC_BODY(pass_decision_is_a_table, tc)
{
	/* Even and the same: stable.  Odd, or changed: not. */
	ATF_CHECK(arm64_pcie_kept_stable(0, 0));
	ATF_CHECK(arm64_pcie_kept_stable(8, 8));
	ATF_CHECK(!arm64_pcie_kept_stable(1, 1));
	ATF_CHECK(!arm64_pcie_kept_stable(7, 7));
	ATF_CHECK(!arm64_pcie_kept_stable(2, 4));
	ATF_CHECK(!arm64_pcie_kept_stable(1, 2));
	ATF_CHECK(!arm64_pcie_kept_stable(2, 3));
	/* The counter wraps and stays a sequence. */
	ATF_CHECK(arm64_pcie_kept_stable(UINT32_MAX - 1, UINT32_MAX - 1));
	ATF_CHECK(!arm64_pcie_kept_stable(UINT32_MAX, 0));
	ATF_CHECK_EQ(arm64_pcie_kept_pass(true, false),
	    ARM64_PCIE_KEPT_PASS_DONE);
	ATF_CHECK_EQ(arm64_pcie_kept_pass(true, true),
	    ARM64_PCIE_KEPT_PASS_DONE);
	ATF_CHECK_EQ(arm64_pcie_kept_pass(false, false),
	    ARM64_PCIE_KEPT_PASS_AGAIN);
	ATF_CHECK_EQ(arm64_pcie_kept_pass(false, true),
	    ARM64_PCIE_KEPT_PASS_GIVE_UP);
}

/* How a stand-in for the kernel answers whether the machine is stopped. */
struct stop_probe {
	u_int	calls;		/* how often it was asked */
	u_int	stop_at;	/* the call that says stopped; 0: never */
	struct arm64_pcie_kept *finish;	/* a writer that ends at call one */
};

static bool
stop_probe_fn(void *arg)
{
	struct stop_probe *p = arg;

	p->calls++;
	if (p->finish != NULL && p->calls == 1) {
		/* The writer was slow: it puts the table right, and ends. */
		memset(p->finish->range, 0, sizeof(p->finish->range));
		p->finish->seq = 2;
	}
	return (p->stop_at != 0 && p->calls >= p->stop_at);
}

/*
 * A CPU stopped in the middle of a change leaves the sequence number odd for
 * good: a reader that is asked whether the machine is stopped gives up with
 * the range kept, for a range that is kept and for one that is not, after
 * the number of passes that the stand-in lets go by, and it asks only when a
 * pass was not stable.
 */
ATF_TC_WITHOUT_HEAD(stopped_machine_keeps_the_range);
ATF_TC_BODY(stopped_machine_keeps_the_range, tc)
{
	struct stop_probe p = { .stop_at = 3 };

	memset(&kept, 0, sizeof(kept));
	kept.seq = 1;			/* a writer that never ends */
	ATF_CHECK(arm64_pcie_kept_overlaps_stoppable(&kept, NEVER_PA, PAGE,
	    stop_probe_fn, &p));
	ATF_CHECK_EQ(p.calls, 3U);
	/* A table that is not being changed is never asked about. */
	kept.seq = 2;
	p = (struct stop_probe){ .stop_at = 1 };
	ATF_CHECK(!arm64_pcie_kept_overlaps_stoppable(&kept, NEVER_PA, PAGE,
	    stop_probe_fn, &p));
	ATF_CHECK_EQ(p.calls, 0U);
	ATF_CHECK(arm64_pcie_kept_add(&kept, NEVER_PA, PAGE) ==
	    ARM64_PCIE_KEPT_OK);
	ATF_CHECK(arm64_pcie_kept_overlaps_stoppable(&kept, NEVER_PA, PAGE,
	    stop_probe_fn, &p));
	ATF_CHECK_EQ(p.calls, 0U);
	ATF_CHECK(!arm64_pcie_kept_overlaps_stoppable(&kept, STAY_PA, PAGE,
	    stop_probe_fn, &p));
	ATF_CHECK_EQ(p.calls, 0U);
}

/*
 * A pass that a writer overlapped is made again, and the answer is the one of
 * the table the writer left: the half-changed table that the first pass read
 * covers the probe, the one that the writer ends with does not.
 */
ATF_TC_WITHOUT_HEAD(overlapped_pass_is_read_again);
ATF_TC_BODY(overlapped_pass_is_read_again, tc)
{
	struct stop_probe p = { .finish = &kept };

	memset(&kept, 0, sizeof(kept));
	/* Half of a release: the start is zeroed, the end is not yet. */
	kept.range[0].start = 0;
	kept.range[0].end = CHURN_PA + PAGE;
	/* The reader looks only as far as the last slot in use: this one is. */
	kept.high = 1;
	ATF_REQUIRE(arm64_pcie_overlap(NEVER_PA, PAGE, kept.range[0].start,
	    kept.range[0].end));
	kept.seq = 1;
	ATF_CHECK(!arm64_pcie_kept_overlaps_stoppable(&kept, NEVER_PA, PAGE,
	    stop_probe_fn, &p));
	ATF_CHECK_EQ(p.calls, 1U);
}

/*
 * A reader never sees a half-changed table, and the test shows that it was
 * made to: several readers read a range that stays kept and one that is never
 * kept while a writer adds and releases a range whose half-released form
 * (start zeroed, end not yet) covers the one that is never kept.  The readers
 * go on until the passes that were made again have been counted RETRIES_WANTED
 * times, or a bound of time is hit; a reader with no retry, or a writer that
 * does not bump the sequence number, sees no retry, or a torn answer, and the
 * test fails every time.
 */
#define	READERS		4
/* The fewest CPUs on which a reader can overlap a writer. */
#define	MIN_CPUS	2
#define	RETRIES_WANTED	100
#define	READ_BOUND_SEC	5
/* How many reads go by between two looks at the clock. */
#define	CLOCK_EVERY	256

static uint32_t retries;	/* passes made again, over all readers */
static uint32_t torn_answers;	/* answers that the table did not give */
static bool churn_done;
static struct timespec read_deadline;

static bool
count_retry(void *arg __unused)
{

	__atomic_fetch_add(&retries, 1, __ATOMIC_RELAXED);
	return (false);
}

static void *
churn(void *arg __unused)
{

	while (!__atomic_load_n(&churn_done, __ATOMIC_ACQUIRE)) {
		(void)arm64_pcie_kept_add(&kept, CHURN_PA, PAGE);
		(void)arm64_pcie_kept_remove(&kept, CHURN_PA, PAGE);
	}
	return (NULL);
}

static bool
past_deadline(void)
{
	struct timespec now;

	clock_gettime(CLOCK_MONOTONIC, &now);
	return (now.tv_sec > read_deadline.tv_sec ||
	    (now.tv_sec == read_deadline.tv_sec &&
	    now.tv_nsec >= read_deadline.tv_nsec));
}

static void *
reader(void *arg __unused)
{
	u_int i;

	for (i = 0; __atomic_load_n(&retries, __ATOMIC_RELAXED) <
	    RETRIES_WANTED; i++) {
		if (!arm64_pcie_kept_overlaps_stoppable(&kept, STAY_PA, PAGE,
		    count_retry, NULL))
			__atomic_fetch_add(&torn_answers, 1, __ATOMIC_RELAXED);
		if (arm64_pcie_kept_overlaps_stoppable(&kept, NEVER_PA, PAGE,
		    count_retry, NULL))
			__atomic_fetch_add(&torn_answers, 1, __ATOMIC_RELAXED);
		if (i % CLOCK_EVERY == 0 && past_deadline())
			break;
	}
	return (NULL);
}

ATF_TC_WITHOUT_HEAD(readers_never_see_a_torn_table);
ATF_TC_BODY(readers_never_see_a_torn_table, tc)
{
	pthread_t writer, readers[READERS];
	u_int i;

	/* A reader and a writer that never run together never overlap. */
	if (sysconf(_SC_NPROCESSORS_ONLN) < MIN_CPUS)
		atf_tc_skip("a torn table can be read only with two CPUs");
	memset(&kept, 0, sizeof(kept));
	retries = torn_answers = 0;
	churn_done = false;
	ATF_REQUIRE_EQ(arm64_pcie_kept_add(&kept, STAY_PA, PAGE),
	    ARM64_PCIE_KEPT_OK);
	/* The half-released churned range covers what is never kept. */
	ATF_REQUIRE(arm64_pcie_overlap(NEVER_PA, PAGE, 0, CHURN_PA + PAGE));
	ATF_REQUIRE_EQ(clock_gettime(CLOCK_MONOTONIC, &read_deadline), 0);
	read_deadline.tv_sec += READ_BOUND_SEC;
	ATF_REQUIRE_EQ(pthread_create(&writer, NULL, churn, NULL), 0);
	for (i = 0; i < READERS; i++)
		ATF_REQUIRE_EQ(pthread_create(&readers[i], NULL, reader, NULL),
		    0);
	for (i = 0; i < READERS; i++)
		ATF_REQUIRE_EQ(pthread_join(readers[i], NULL), 0);
	__atomic_store_n(&churn_done, true, __ATOMIC_RELEASE);
	ATF_REQUIRE_EQ(pthread_join(writer, NULL), 0);
	ATF_CHECK_EQ_MSG(torn_answers, 0U, "%u answers of a torn table",
	    torn_answers);
	ATF_CHECK_MSG(retries >= RETRIES_WANTED, "only %u passes were made "
	    "again: the window of a torn table was not exercised", retries);
	ATF_CHECK_EQ(arm64_pcie_kept_count(&kept), 1);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, pass_decision_is_a_table);
	ATF_TP_ADD_TC(tp, stopped_machine_keeps_the_range);
	ATF_TP_ADD_TC(tp, overlapped_pass_is_read_again);
	ATF_TP_ADD_TC(tp, readers_never_see_a_torn_table);
	return (atf_no_error());
}
