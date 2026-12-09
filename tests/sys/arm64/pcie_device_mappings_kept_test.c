/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the ranges that a driver keeps (pcie_kept_ranges.h): any number
 * of drivers and ranges, overlaps, the capacity, whole pages only, and the
 * rule that leaves a kept range as it was asked for.  The readers against a
 * writer are in pcie_device_mappings_kept_race_test.c.
 */

#include <sys/param.h>

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <atf-c.h>

#include "pcie_device_mappings.h"
#include "pcie_kept_ranges.h"

/* Distinct stand-ins for the attributes that the policy tells apart. */
#define	UC	1
#define	WC	2
#define	WB	3
#define	DEV	4
#define	BULK	5
#define	NP	6

static const struct arm64_pcie_attrs attrs = {
	.uncacheable = UC, .write_combining = WC, .write_back = WB,
	.device = DEV, .device_bulk = BULK, .device_np = NP,
};

#define	PAGE		((uint64_t)PAGE_SIZE)
#define	CARVEOUT	UINT64_C(0x100000000)	/* a firmware carve-out, not RAM */
#define	CARVEOUT_SIZE	0x10000000UL

static struct arm64_pcie_kept kept;

/* What the rule gives a mapping of a page of a window, kept ranges known. */
static int
page_attr(uint64_t pa, int attr)
{
	bool in_ram = arm64_pcie_kept_overlaps(&kept, pa, PAGE);

	return (arm64_pcie_memattr_policy(&attrs, attr, in_ram, true));
}

ATF_TC_WITHOUT_HEAD(nothing_is_kept_at_first);
ATF_TC_BODY(nothing_is_kept_at_first, tc)
{
	memset(&kept, 0, sizeof(kept));
	ATF_CHECK(!arm64_pcie_kept_overlaps(&kept, 0, PAGE));
	ATF_CHECK(!arm64_pcie_kept_overlaps(&kept, CARVEOUT, PAGE));
	ATF_CHECK_EQ(arm64_pcie_kept_count(&kept), 0);
	ATF_CHECK_EQ(page_attr(CARVEOUT, WB), DEV);
}

/* A kept range keeps what was asked for, every attribute; the rest does not. */
ATF_TC_WITHOUT_HEAD(kept_range_is_left_alone_like_ram);
ATF_TC_BODY(kept_range_is_left_alone_like_ram, tc)
{
	int attr;

	memset(&kept, 0, sizeof(kept));
	ATF_REQUIRE_EQ(arm64_pcie_kept_add(&kept, CARVEOUT, CARVEOUT_SIZE),
	    ARM64_PCIE_KEPT_OK);
	for (attr = UC; attr <= NP; attr++) {
		ATF_CHECK_EQ(page_attr(CARVEOUT, attr), attr);
		ATF_CHECK_EQ(page_attr(CARVEOUT + CARVEOUT_SIZE - PAGE, attr),
		    attr);
	}
	/* One page outside either end is a window as before. */
	ATF_CHECK_EQ(page_attr(CARVEOUT - PAGE, WB), DEV);
	ATF_CHECK_EQ(page_attr(CARVEOUT + CARVEOUT_SIZE, WB), DEV);
	ATF_CHECK_EQ(page_attr(CARVEOUT - PAGE, WC), BULK);
	/* A mapping that is partly kept is kept, as one partly RAM is. */
	ATF_CHECK(arm64_pcie_kept_overlaps(&kept, CARVEOUT - PAGE, 2 * PAGE));
	ATF_CHECK(arm64_pcie_kept_overlaps(&kept,
	    CARVEOUT + CARVEOUT_SIZE - PAGE, 2 * PAGE));
}

ATF_TC_WITHOUT_HEAD(release_makes_it_a_window_again);
ATF_TC_BODY(release_makes_it_a_window_again, tc)
{
	memset(&kept, 0, sizeof(kept));
	ATF_REQUIRE_EQ(arm64_pcie_kept_add(&kept, CARVEOUT, CARVEOUT_SIZE),
	    ARM64_PCIE_KEPT_OK);
	ATF_CHECK_EQ(page_attr(CARVEOUT, WB), WB);
	ATF_CHECK_EQ(arm64_pcie_kept_remove(&kept, CARVEOUT, CARVEOUT_SIZE),
	    ARM64_PCIE_KEPT_OK);
	ATF_CHECK_EQ(page_attr(CARVEOUT, WB), DEV);
	ATF_CHECK_EQ(arm64_pcie_kept_count(&kept), 0);
	/* Releasing what is not kept, or with other bounds, is refused. */
	ATF_CHECK_EQ(arm64_pcie_kept_remove(&kept, CARVEOUT, CARVEOUT_SIZE),
	    ARM64_PCIE_KEPT_NOT_FOUND);
	ATF_REQUIRE_EQ(arm64_pcie_kept_add(&kept, CARVEOUT, CARVEOUT_SIZE),
	    ARM64_PCIE_KEPT_OK);
	ATF_CHECK_EQ(arm64_pcie_kept_remove(&kept, CARVEOUT, PAGE),
	    ARM64_PCIE_KEPT_NOT_FOUND);
	ATF_CHECK_EQ(arm64_pcie_kept_remove(&kept, CARVEOUT + PAGE,
	    CARVEOUT_SIZE - PAGE), ARM64_PCIE_KEPT_NOT_FOUND);
	ATF_CHECK_EQ(arm64_pcie_kept_count(&kept), 1);
}

/* Bad ranges are refused, and change nothing. */
ATF_TC_WITHOUT_HEAD(bad_ranges_are_refused);
ATF_TC_BODY(bad_ranges_are_refused, tc)
{
	memset(&kept, 0, sizeof(kept));
	ATF_CHECK_EQ(arm64_pcie_kept_add(&kept, CARVEOUT, 0),
	    ARM64_PCIE_KEPT_INVALID);
	ATF_CHECK_EQ(arm64_pcie_kept_add(&kept, UINT64_MAX - PAGE + 1,
	    2 * PAGE), ARM64_PCIE_KEPT_INVALID);
	ATF_CHECK_EQ(arm64_pcie_kept_add(&kept, UINT64_MAX, 1),
	    ARM64_PCIE_KEPT_INVALID);
	ATF_CHECK_EQ(arm64_pcie_kept_remove(&kept, CARVEOUT, 0),
	    ARM64_PCIE_KEPT_INVALID);
	ATF_CHECK_EQ(arm64_pcie_kept_count(&kept), 0);
	/* A range ends below the end of the address space, which is no page. */
	ATF_CHECK_EQ(arm64_pcie_kept_add(&kept, UINT64_MAX - PAGE + 1, PAGE),
	    ARM64_PCIE_KEPT_INVALID);
	ATF_CHECK_EQ(arm64_pcie_kept_add(&kept, UINT64_MAX - 2 * PAGE + 1,
	    PAGE), ARM64_PCIE_KEPT_OK);
	ATF_CHECK(arm64_pcie_kept_overlaps(&kept, UINT64_MAX - 2 * PAGE + 1,
	    PAGE));
}

/* The error numbers that the kernel gives back. */
ATF_TC_WITHOUT_HEAD(results_are_error_numbers);
ATF_TC_BODY(results_are_error_numbers, tc)
{
	ATF_CHECK_EQ(arm64_pcie_kept_errno(ARM64_PCIE_KEPT_OK), 0);
	ATF_CHECK_EQ(arm64_pcie_kept_errno(ARM64_PCIE_KEPT_INVALID), EINVAL);
	ATF_CHECK_EQ(arm64_pcie_kept_errno(ARM64_PCIE_KEPT_UNALIGNED), EINVAL);
	ATF_CHECK_EQ(arm64_pcie_kept_errno(ARM64_PCIE_KEPT_FULL), ENOSPC);
	ATF_CHECK_EQ(arm64_pcie_kept_errno(ARM64_PCIE_KEPT_NOT_FOUND), ENOENT);
}

/*
 * A range is whole pages: one that does not start and end on a page boundary
 * is refused, not rounded out, and changes nothing; a release of one is
 * refused as well, and one that is bad in two ways says the first.
 */
ATF_TC_WITHOUT_HEAD(ranges_are_whole_pages);
ATF_TC_BODY(ranges_are_whole_pages, tc)
{
	uint64_t pa, size;

	memset(&kept, 0, sizeof(kept));
	for (pa = CARVEOUT; pa < CARVEOUT + 2; pa++)
		for (size = PAGE; size < PAGE + 2; size++)
			ATF_CHECK_EQ_MSG(arm64_pcie_kept_add(&kept, pa, size),
			    pa == CARVEOUT && size == PAGE ?
			    ARM64_PCIE_KEPT_OK : ARM64_PCIE_KEPT_UNALIGNED,
			    "pa %#jx size %#jx", (uintmax_t)pa,
			    (uintmax_t)size);
	/* Only the whole page was kept, and not a byte beside it. */
	ATF_CHECK_EQ(arm64_pcie_kept_count(&kept), 1);
	ATF_CHECK(arm64_pcie_kept_overlaps(&kept, CARVEOUT, PAGE));
	ATF_CHECK(!arm64_pcie_kept_overlaps(&kept, CARVEOUT + PAGE, PAGE));
	ATF_CHECK(!arm64_pcie_kept_overlaps(&kept, CARVEOUT - PAGE, PAGE));
	/* Smaller than a page, and larger but not whole. */
	ATF_CHECK_EQ(arm64_pcie_kept_add(&kept, CARVEOUT + PAGE, 0x100),
	    ARM64_PCIE_KEPT_UNALIGNED);
	ATF_CHECK_EQ(arm64_pcie_kept_add(&kept, CARVEOUT + PAGE,
	    PAGE + 0x100), ARM64_PCIE_KEPT_UNALIGNED);
	ATF_CHECK_EQ(arm64_pcie_kept_add(&kept, CARVEOUT + PAGE + 0x100,
	    PAGE), ARM64_PCIE_KEPT_UNALIGNED);
	ATF_CHECK_EQ(arm64_pcie_kept_count(&kept), 1);
	/* A release of what could never be kept is refused the same way. */
	ATF_CHECK_EQ(arm64_pcie_kept_remove(&kept, CARVEOUT + 1, PAGE),
	    ARM64_PCIE_KEPT_UNALIGNED);
	ATF_CHECK_EQ(arm64_pcie_kept_remove(&kept, CARVEOUT, PAGE - 1),
	    ARM64_PCIE_KEPT_UNALIGNED);
	ATF_CHECK_EQ(arm64_pcie_kept_remove(&kept, CARVEOUT, PAGE),
	    ARM64_PCIE_KEPT_OK);
	/* An empty or a wrapping range is invalid before it is unaligned. */
	ATF_CHECK_EQ(arm64_pcie_kept_add(&kept, CARVEOUT + 1, 0),
	    ARM64_PCIE_KEPT_INVALID);
	ATF_CHECK_EQ(arm64_pcie_kept_add(&kept, UINT64_MAX - 1, 4),
	    ARM64_PCIE_KEPT_INVALID);
	ATF_CHECK_EQ(arm64_pcie_kept_count(&kept), 0);
}

/*
 * Several drivers, several ranges: each is kept, none is mistaken for
 * another, and releasing one leaves the others kept.
 */
ATF_TC_WITHOUT_HEAD(several_drivers_several_ranges);
ATF_TC_BODY(several_drivers_several_ranges, tc)
{
	uint64_t base;
	u_int i;

	memset(&kept, 0, sizeof(kept));
	for (i = 0; i < ARM64_PCIE_KEPT_RANGES_MAX; i++) {
		base = CARVEOUT + (uint64_t)i * 4 * PAGE;
		ATF_REQUIRE_EQ(arm64_pcie_kept_add(&kept, base, 2 * PAGE),
		    ARM64_PCIE_KEPT_OK);
	}
	ATF_CHECK_EQ(arm64_pcie_kept_count(&kept), ARM64_PCIE_KEPT_RANGES_MAX);
	for (i = 0; i < ARM64_PCIE_KEPT_RANGES_MAX; i++) {
		base = CARVEOUT + (uint64_t)i * 4 * PAGE;
		ATF_CHECK_EQ(page_attr(base, WB), WB);
		ATF_CHECK_EQ(page_attr(base + PAGE, WB), WB);
		/* The two pages between this range and the next are not. */
		ATF_CHECK_EQ(page_attr(base + 2 * PAGE, WB), DEV);
		ATF_CHECK_EQ(page_attr(base + 3 * PAGE, WB), DEV);
	}
	/* Release every other one, from the middle out. */
	for (i = 0; i < ARM64_PCIE_KEPT_RANGES_MAX; i += 2) {
		base = CARVEOUT + (uint64_t)i * 4 * PAGE;
		ATF_REQUIRE_EQ(arm64_pcie_kept_remove(&kept, base, 2 * PAGE),
		    ARM64_PCIE_KEPT_OK);
	}
	for (i = 0; i < ARM64_PCIE_KEPT_RANGES_MAX; i++) {
		base = CARVEOUT + (uint64_t)i * 4 * PAGE;
		ATF_CHECK_EQ(page_attr(base, WB), i % 2 == 0 ? DEV : WB);
	}
}

/*
 * The capacity: one past it is refused with its own answer, nothing changes,
 * and a released slot is taken again.
 */
ATF_TC_WITHOUT_HEAD(capacity_is_named_and_refused_past);
ATF_TC_BODY(capacity_is_named_and_refused_past, tc)
{
	uint64_t base = CARVEOUT;
	u_int i;

	memset(&kept, 0, sizeof(kept));
	for (i = 0; i < ARM64_PCIE_KEPT_RANGES_MAX; i++)
		ATF_REQUIRE_EQ(arm64_pcie_kept_add(&kept, base + i * 4 * PAGE,
		    PAGE), ARM64_PCIE_KEPT_OK);
	ATF_CHECK_EQ(arm64_pcie_kept_add(&kept, base + 0x10000000UL, PAGE),
	    ARM64_PCIE_KEPT_FULL);
	ATF_CHECK_EQ(page_attr(base + 0x10000000UL, WB), DEV);
	ATF_CHECK_EQ(arm64_pcie_kept_count(&kept), ARM64_PCIE_KEPT_RANGES_MAX);
	ATF_REQUIRE_EQ(arm64_pcie_kept_remove(&kept, base + 5 * 4 * PAGE, PAGE),
	    ARM64_PCIE_KEPT_OK);
	ATF_CHECK_EQ(arm64_pcie_kept_add(&kept, base + 0x10000000UL, PAGE),
	    ARM64_PCIE_KEPT_OK);
	ATF_CHECK_EQ(page_attr(base + 0x10000000UL, WB), WB);
	ATF_CHECK_EQ(page_attr(base + 5 * 4 * PAGE, WB), DEV);
}

/*
 * Overlaps: each registration is its own, the kept part is the union, a
 * second registration of the same range is a second one, and releasing one
 * leaves what the other still keeps.
 */
ATF_TC_WITHOUT_HEAD(overlapping_registrations_are_a_union);
ATF_TC_BODY(overlapping_registrations_are_a_union, tc)
{
	uint64_t a = CARVEOUT;		/* a: pages 0-3 */
	uint64_t b = CARVEOUT + 2 * PAGE;	/* b: pages 2-5, overlaps a */

	memset(&kept, 0, sizeof(kept));
	ATF_REQUIRE_EQ(arm64_pcie_kept_add(&kept, a, 4 * PAGE),
	    ARM64_PCIE_KEPT_OK);
	ATF_REQUIRE_EQ(arm64_pcie_kept_add(&kept, b, 4 * PAGE),
	    ARM64_PCIE_KEPT_OK);
	ATF_CHECK_EQ(arm64_pcie_kept_count(&kept), 2);
	ATF_CHECK_EQ(page_attr(a, WB), WB);
	ATF_CHECK_EQ(page_attr(a + 5 * PAGE, WB), WB);
	ATF_CHECK_EQ(page_attr(a + 6 * PAGE, WB), DEV);
	/* Releasing a leaves pages 2-5 kept by b, and pages 0-1 not. */
	ATF_REQUIRE_EQ(arm64_pcie_kept_remove(&kept, a, 4 * PAGE),
	    ARM64_PCIE_KEPT_OK);
	ATF_CHECK_EQ(page_attr(a, WB), DEV);
	ATF_CHECK_EQ(page_attr(a + PAGE, WB), DEV);
	ATF_CHECK_EQ(page_attr(a + 2 * PAGE, WB), WB);
	ATF_CHECK_EQ(page_attr(a + 5 * PAGE, WB), WB);
	/* The same range twice is two registrations, released one by one. */
	ATF_REQUIRE_EQ(arm64_pcie_kept_add(&kept, b, 4 * PAGE),
	    ARM64_PCIE_KEPT_OK);
	ATF_CHECK_EQ(arm64_pcie_kept_count(&kept), 2);
	ATF_REQUIRE_EQ(arm64_pcie_kept_remove(&kept, b, 4 * PAGE),
	    ARM64_PCIE_KEPT_OK);
	ATF_CHECK_EQ(page_attr(b, WB), WB);
	ATF_REQUIRE_EQ(arm64_pcie_kept_remove(&kept, b, 4 * PAGE),
	    ARM64_PCIE_KEPT_OK);
	ATF_CHECK_EQ(page_attr(b, WB), DEV);
	ATF_CHECK_EQ(arm64_pcie_kept_remove(&kept, b, 4 * PAGE),
	    ARM64_PCIE_KEPT_NOT_FOUND);
}

/* Every attribute of the rule against a reference over random ranges. */
ATF_TC_WITHOUT_HEAD(kept_overlap_against_a_reference);
ATF_TC_BODY(kept_overlap_against_a_reference, tc)
{
	uint64_t start[ARM64_PCIE_KEPT_RANGES_MAX];
	uint64_t len[ARM64_PCIE_KEPT_RANGES_MAX];
	uint64_t pa, size;
	u_int i, n, round;
	bool want;

	srandom(7);
	for (round = 0; round < 200; round++) {
		memset(&kept, 0, sizeof(kept));
		n = random() % (ARM64_PCIE_KEPT_RANGES_MAX + 1);
		for (i = 0; i < n; i++) {
			start[i] = (uint64_t)(random() % 4096) * PAGE;
			len[i] = (uint64_t)(1 + random() % 16) * PAGE;
			ATF_REQUIRE_EQ(arm64_pcie_kept_add(&kept, start[i],
			    len[i]), ARM64_PCIE_KEPT_OK);
		}
		for (i = 0; i < 100; i++) {
			pa = (uint64_t)(random() % 4200) * PAGE;
			size = (uint64_t)(1 + random() % 8) * PAGE;
			want = false;
			for (u_int j = 0; j < n; j++)
				if (pa < start[j] + len[j] &&
				    start[j] < pa + size)
					want = true;
			ATF_REQUIRE_MSG(arm64_pcie_kept_overlaps(&kept, pa,
			    size) == want, "round %u pa %#jx size %#jx", round,
			    (uintmax_t)pa, (uintmax_t)size);
		}
	}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, nothing_is_kept_at_first);
	ATF_TP_ADD_TC(tp, kept_range_is_left_alone_like_ram);
	ATF_TP_ADD_TC(tp, release_makes_it_a_window_again);
	ATF_TP_ADD_TC(tp, bad_ranges_are_refused);
	ATF_TP_ADD_TC(tp, results_are_error_numbers);
	ATF_TP_ADD_TC(tp, ranges_are_whole_pages);
	ATF_TP_ADD_TC(tp, several_drivers_several_ranges);
	ATF_TP_ADD_TC(tp, capacity_is_named_and_refused_past);
	ATF_TP_ADD_TC(tp, overlapping_registrations_are_a_union);
	ATF_TP_ADD_TC(tp, kept_overlap_against_a_reference);
	return (atf_no_error());
}
