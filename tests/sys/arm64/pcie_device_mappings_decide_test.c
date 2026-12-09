/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the cheap decision made for each page of a window: the RAM map
 * sorted and searched (against the linear scan over random tables, which is
 * the reference), the attributes that the rule cannot change left alone with
 * no scan, and the kept ranges read only as far as they are used.  The seed
 * is printed.
 */

#include <sys/param.h>

#include <stdint.h>
#include <string.h>

#include <atf-c.h>

#include "weird_common.h"
#include "pcie_device_mappings.h"
#include "pcie_kept_ranges.h"

/* Distinct stand-ins for the attributes that the policy tells apart. */
#define	UC	1
#define	WC	2
#define	WB	3
#define	DEV	4
#define	BULK	5
#define	NP	6
#define	OTHER	7

#define	MAX_RANGES	64	/* the room of the RAM map of the kernel */
#define	W	ARM64_PCIE_RAM_RANGE_WORDS	/* words of one range: start, end */
#define	TABLES		400	/* random RAM maps of each test */
#define	ASKS_PER_TABLE	400	/* random accesses against each map */
#define	TOP_BITS	40
#define	NEAR_EDGES	3
#define	LONGEST		16
#define	BIG_RANGE_PAGES_LOG2	20	/* a BAR of 4 GiB at 4 KiB pages */
#define	PAGES_IN_BIG_RANGE	(1U << BIG_RANGE_PAGES_LOG2)
#define	COIN()		(weird_below(2) == 0)	/* one in two */
#define	KEPT_LONGEST_PAGES	8	/* the most pages of a kept range */
#define	HALF_PAGE	(PAGE_SIZE / 2)
#define	KEPT_PROBES	16	/* accesses asked after each change */
#define	EDGE_OFFSETS	(2 * NEAR_EDGES + 1)	/* before, at and after an edge */
#define	KEPT_STEPS	20000

static const struct arm64_pcie_attrs attrs = {
	.uncacheable = UC, .write_combining = WC, .write_back = WB,
	.device = DEV, .device_bulk = BULK, .device_np = NP,
};

/* The shapes of a random range, as a firmware could give them. */
enum range_shape {
	SHAPE_EMPTY,		/* start == end */
	SHAPE_BACKWARDS,	/* end before start */
	SHAPE_AT_TOP,		/* ends at the top of the address space */
	SHAPE_PLAIN,		/* any other */
	SHAPE_COUNT
};

/* A random RAM map as physmem_all() gives it: any order, any overlap. */
static u_int
random_words(uint64_t *words)
{
	u_int n, i;
	uint64_t start, len;

	n = weird_below(MAX_RANGES + 1);
	for (i = 0; i < n; i++) {
		start = weird_next() >> (64 - TOP_BITS);
		len = weird_next() >> (64 - TOP_BITS) >> weird_below(TOP_BITS);
		/* Empty ranges, backwards ranges, and the top of the space. */
		switch (weird_below(SHAPE_COUNT * 2)) {
		case SHAPE_EMPTY:
			len = 0;
			break;
		case SHAPE_BACKWARDS:
			words[W * i] = start + len;
			words[W * i + 1] = start;
			continue;
		case SHAPE_AT_TOP:
			start = UINT64_MAX - len;
			break;
		default:
			break;
		}
		words[W * i] = start;
		words[W * i + 1] = start + len;
	}
	return (W * n);
}

static u_int
normalize(const uint64_t *words, u_int nwords,
    struct arm64_pcie_ram_range *r)
{
	u_int i;

	for (i = 0; i + W <= nwords; i += W) {
		r[i / W].start = words[i];
		r[i / W].end = words[i + 1];
	}
	return (arm64_pcie_ram_normalize(r, nwords / W));
}

/* One access, decided both ways. */
#define	CHECK_SAME(pa, size)						\
	ATF_REQUIRE_MSG(arm64_pcie_ram_overlaps(r, nr, (pa), (size)) ==	\
	    arm64_pcie_in_ram((pa), (size), words, nwords),		\
	    "pa %#jx size %#jx, %u ranges", (uintmax_t)(pa),		\
	    (uintmax_t)(size), nwords / W)

ATF_TC_WITHOUT_HEAD(decide_ram_search_is_the_linear_scan);
ATF_TC_BODY(decide_ram_search_is_the_linear_scan, tc)
{
	uint64_t words[W * MAX_RANGES], pa, size;
	struct arm64_pcie_ram_range r[MAX_RANGES];
	u_int nwords, nr, t, i, k;

	weird_seed(11);
	for (t = 0; t < TABLES; t++) {
		nwords = random_words(words);
		nr = normalize(words, nwords, r);
		for (i = 0; i < ASKS_PER_TABLE; i++) {
			pa = weird_next() >> weird_below(64);
			size = weird_next() >> weird_below(64);
			if (COIN())
				size = weird_below(LONGEST);
			CHECK_SAME(pa, size);
		}
		/* Every byte around the ends of every range. */
		for (i = 0; i < nwords; i++)
			for (k = 0; k < EDGE_OFFSETS; k++) {
				pa = words[i] + k - NEAR_EDGES;
				for (size = 0; size <= LONGEST; size++)
					CHECK_SAME(pa, size);
			}
	}
}

ATF_TC_WITHOUT_HEAD(decide_a_large_range_page_by_page);
ATF_TC_BODY(decide_a_large_range_page_by_page, tc)
{
	uint64_t words[W * MAX_RANGES], pa, size;
	struct arm64_pcie_ram_range r[MAX_RANGES];
	u_int nwords, nr, t, i;

	weird_seed(12);
	for (t = 0; t < TABLES / 40; t++) {
		nwords = random_words(words);
		nr = normalize(words, nwords, r);
		/* A BAR of a million pages, at a random place, page by page. */
		pa = (weird_next() >> (64 - TOP_BITS)) & ~(uint64_t)PAGE_MASK;
		size = PAGE_SIZE;
		for (i = 0; i < PAGES_IN_BIG_RANGE; i++, pa += PAGE_SIZE)
			CHECK_SAME(pa, size);
	}
}

ATF_TC_WITHOUT_HEAD(decide_normalized_map_is_sorted_and_separate);
ATF_TC_BODY(decide_normalized_map_is_sorted_and_separate, tc)
{
	uint64_t words[W * MAX_RANGES];
	struct arm64_pcie_ram_range r[MAX_RANGES];
	u_int nwords, nr, t, i;

	weird_seed(13);
	for (t = 0; t < TABLES; t++) {
		nwords = random_words(words);
		nr = normalize(words, nwords, r);
		ATF_REQUIRE(nr <= nwords / W);
		for (i = 0; i < nr; i++) {
			ATF_REQUIRE(r[i].start < r[i].end);
			if (i > 0)
				ATF_REQUIRE_MSG(r[i - 1].end < r[i].start,
				    "range %u touches or overlaps the last", i);
		}
	}
	/* No ranges is a map that has no RAM. */
	ATF_CHECK_EQ(arm64_pcie_ram_normalize(r, 0), 0);
	ATF_CHECK(!arm64_pcie_ram_overlaps(r, 0, 0, UINT64_MAX));
}

ATF_TC_WITHOUT_HEAD(decide_attribute_the_rule_cannot_change_skips_the_scans);
ATF_TC_BODY(decide_attribute_the_rule_cannot_change_skips_the_scans, tc)
{
	int attr;
	bool window_page, in_ram, may;

	for (window_page = false; ; window_page = true) {
		for (attr = 0; attr <= OTHER + 1; attr++) {
			may = arm64_pcie_attr_may_change(&attrs, attr,
			    window_page);
			/* Where it is not RAM the rule changes it, or not. */
			ATF_CHECK_EQ(may, arm64_pcie_memattr_policy(&attrs,
			    attr, false, window_page) != attr);
			/* An attribute that cannot change needs no scan. */
			for (in_ram = false; ; in_ram = true) {
				if (!may)
					ATF_CHECK_EQ(arm64_pcie_memattr_policy(
					    &attrs, attr, in_ram, window_page),
					    attr);
				if (in_ram)
					break;
			}
		}
		if (window_page)
			break;
	}
	ATF_CHECK(arm64_pcie_attr_may_change(&attrs, UC, false));
	ATF_CHECK(arm64_pcie_attr_may_change(&attrs, WC, false));
	ATF_CHECK(!arm64_pcie_attr_may_change(&attrs, WB, false));
	ATF_CHECK(arm64_pcie_attr_may_change(&attrs, WB, true));
	ATF_CHECK(!arm64_pcie_attr_may_change(&attrs, DEV, true));
}

/* The slots of the table, one by one: the reference for the short scan. */
static bool
ref_kept(const struct arm64_pcie_kept *k, uint64_t pa, uint64_t size)
{
	u_int i;

	for (i = 0; i < ARM64_PCIE_KEPT_RANGES_MAX; i++)
		if (arm64_pcie_overlap(pa, size, k->range[i].start,
		    k->range[i].end))
			return (true);
	return (false);
}

/* One past the last slot in use. */
static u_int
ref_high(const struct arm64_pcie_kept *k)
{
	u_int i;

	for (i = ARM64_PCIE_KEPT_RANGES_MAX; i > 0; i--)
		if (k->range[i - 1].start < k->range[i - 1].end)
			return (i);
	return (0);
}

ATF_TC_WITHOUT_HEAD(decide_kept_scan_stops_at_the_last_used_slot);
ATF_TC_BODY(decide_kept_scan_stops_at_the_last_used_slot, tc)
{
	static struct arm64_pcie_kept k;
	uint64_t pa, size, added[ARM64_PCIE_KEPT_RANGES_MAX][2];
	u_int step, i, nadded, which;

	weird_seed(14);
	memset(&k, 0, sizeof(k));
	/* Nothing kept reads no slot at all. */
	ATF_CHECK_EQ(k.high, 0);
	ATF_CHECK(!arm64_pcie_kept_overlaps(&k, 0, UINT64_MAX));
	nadded = 0;
	for (step = 0; step < KEPT_STEPS; step++) {
		if (nadded > 0 && (nadded == ARM64_PCIE_KEPT_RANGES_MAX ||
		    COIN())) {
			which = weird_below(nadded);
			ATF_REQUIRE_EQ(arm64_pcie_kept_remove(&k,
			    added[which][0], added[which][1]),
			    ARM64_PCIE_KEPT_OK);
			added[which][0] = added[nadded - 1][0];
			added[which][1] = added[nadded - 1][1];
			nadded--;
		} else {
			pa = (weird_next() >> (64 - TOP_BITS)) &
			    ~(uint64_t)PAGE_MASK;
			size = (1 + weird_below(KEPT_LONGEST_PAGES)) * PAGE_SIZE;
			ATF_REQUIRE_EQ(arm64_pcie_kept_add(&k, pa, size),
			    ARM64_PCIE_KEPT_OK);
			added[nadded][0] = pa;
			added[nadded][1] = size;
			nadded++;
		}
		ATF_REQUIRE_EQ(k.high, ref_high(&k));
		ATF_REQUIRE_EQ(arm64_pcie_kept_count(&k) == 0, k.high == 0);
		for (i = 0; i < KEPT_PROBES; i++) {
			pa = weird_next() >> (64 - TOP_BITS);
			size = weird_below(4 * PAGE_SIZE);
			if (nadded > 0 && COIN())
				pa = added[weird_below(nadded)][0] +
				    weird_below(PAGE_SIZE) - HALF_PAGE;
			ATF_REQUIRE_MSG(arm64_pcie_kept_overlaps(&k, pa, size) ==
			    ref_kept(&k, pa, size), "pa %#jx size %#jx",
			    (uintmax_t)pa, (uintmax_t)size);
		}
	}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, decide_ram_search_is_the_linear_scan);
	ATF_TP_ADD_TC(tp, decide_a_large_range_page_by_page);
	ATF_TP_ADD_TC(tp, decide_normalized_map_is_sorted_and_separate);
	ATF_TP_ADD_TC(tp,
	    decide_attribute_the_rule_cannot_change_skips_the_scans);
	ATF_TP_ADD_TC(tp, decide_kept_scan_stops_at_the_last_used_slot);
	return (atf_no_error());
}
