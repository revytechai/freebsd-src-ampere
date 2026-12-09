/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* Tests for the policy of the Device mappings (pcie_device_mappings.h). */

#include <sys/param.h>

#include <stdint.h>

#include <atf-c.h>

#include "pcie_device_mappings.h"

/* Distinct stand-ins for the attributes that the policy tells apart. */
#define	UC	1
#define	WC	2
#define	WB	3
#define	DEV	4
#define	BULK	5
#define	NP	6
#define	OTHER	7

static const struct arm64_pcie_attrs attrs = {
	.uncacheable = UC,
	.write_combining = WC,
	.write_back = WB,
	.device = DEV,
	.device_bulk = BULK,
	.device_np = NP,
};

/* The page of a mapping; the sizes and the addresses are the tests' own. */
#define	PAGE		0x1000UL
/* RAM of the tests: two ranges, with a hole that is not RAM between them. */
static const uint64_t ram[] = {
	0x40000000UL, 0x80000000UL,
	UINT64_C(0x200000000), UINT64_C(0x240000000)
};
#define	NRAM		nitems(ram)
#define	HOLE_PA		UINT64_C(0x100000000)	/* between the two ranges of RAM */
#define	RAM_PA		0x50000000UL	/* in the first range */
#define	HIGH_RAM_PA	UINT64_C(0x210000000)	/* in the second range */

static int
policy(uint64_t pa, int attr, bool window_page)
{

	return (arm64_pcie_memattr_policy(&attrs, attr,
	    arm64_pcie_in_ram(pa, PAGE, ram, NRAM), window_page));
}

ATF_TC_WITHOUT_HEAD(range_boundaries);
ATF_TC_BODY(range_boundaries, tc)
{

	ATF_CHECK(!arm64_pcie_in_ram(0x3ffff000UL, PAGE, ram, NRAM));
	ATF_CHECK(arm64_pcie_in_ram(0x3ffff000UL, 2 * PAGE, ram, NRAM));
	ATF_CHECK(arm64_pcie_in_ram(0x40000000UL, PAGE, ram, NRAM));
	ATF_CHECK(arm64_pcie_in_ram(0x7ffff000UL, PAGE, ram, NRAM));
	ATF_CHECK(!arm64_pcie_in_ram(0x80000000UL, PAGE, ram, NRAM));
	ATF_CHECK(arm64_pcie_in_ram(0x7ffff000UL, 2 * PAGE, ram, NRAM));
	ATF_CHECK(!arm64_pcie_in_ram(HOLE_PA, PAGE, ram, NRAM));
	ATF_CHECK(arm64_pcie_in_ram(HIGH_RAM_PA, PAGE, ram, NRAM));
	ATF_CHECK(!arm64_pcie_in_ram(UINT64_C(0x240000000), PAGE, ram, NRAM));
}

/* Nothing is RAM when the machine reports no RAM, and nothing is empty. */
ATF_TC_WITHOUT_HEAD(no_ram_is_everything_a_window);
ATF_TC_BODY(no_ram_is_everything_a_window, tc)
{

	ATF_CHECK(!arm64_pcie_in_ram(RAM_PA, PAGE, NULL, 0));
	ATF_CHECK(!arm64_pcie_in_ram(RAM_PA, PAGE, ram, 0));
	/* A start without an end is not a pair. */
	ATF_CHECK(!arm64_pcie_in_ram(RAM_PA, PAGE, ram, 1));
	/* An empty mapping overlaps nothing. */
	ATF_CHECK(!arm64_pcie_in_ram(RAM_PA, 0, ram, NRAM));
}

/* A RAM map of any size is looked at whole: the last range of many is found. */
ATF_TC_WITHOUT_HEAD(ram_map_of_any_size);
ATF_TC_BODY(ram_map_of_any_size, tc)
{
	/* One range for every 4 KiB of the lower gigabyte, with gaps. */
	enum { RANGES = 512 };
	static uint64_t many[RANGES * ARM64_PCIE_RAM_RANGE_WORDS];
	u_int i;

	for (i = 0; i < RANGES; i++) {
		many[ARM64_PCIE_RAM_RANGE_WORDS * i] = i * 2 * PAGE;
		many[ARM64_PCIE_RAM_RANGE_WORDS * i + 1] = i * 2 * PAGE + PAGE;
	}
	for (i = 0; i < RANGES; i++) {
		ATF_CHECK(arm64_pcie_in_ram(i * 2 * PAGE, PAGE, many,
		    nitems(many)));
		ATF_CHECK(!arm64_pcie_in_ram(i * 2 * PAGE + PAGE, PAGE, many,
		    nitems(many)));
	}
}

ATF_TC_WITHOUT_HEAD(range_overflow);
ATF_TC_BODY(range_overflow, tc)
{
	static const uint64_t top[] = { UINT64_MAX - 0xfffUL, UINT64_MAX };

	/* A range that wraps past the top of the address space. */
	ATF_CHECK(arm64_pcie_in_ram(UINT64_MAX - 0x1ffUL, 0x1000, top, 2));
	ATF_CHECK(arm64_pcie_in_ram(0, UINT64_MAX, ram, NRAM));
	ATF_CHECK(!arm64_pcie_in_ram(UINT64_MAX - 0xfUL, 0x10, ram, NRAM));
}

/*
 * The rule of pcie_device_mappings(4) section 4, a row each, for a mapping
 * of the kernel's and for a page of a window: outside RAM a register mapping
 * is Device, a write-combining window is the bulk Device attribute, Device
 * stays, write-back is Device for a page of a window only, and everything
 * else stays.
 */
ATF_TC_WITHOUT_HEAD(policy_table);
ATF_TC_BODY(policy_table, tc)
{
	/* What is asked for, and what a mapping and a page make of it. */
	static const int asked[] = { UC, WC, WB, DEV, BULK, OTHER };
	static const int kernel[] = { DEV, BULK, WB, DEV, BULK, OTHER };
	static const int page[] = { DEV, BULK, DEV, DEV, BULK, OTHER };
	size_t i;

	for (i = 0; i < nitems(asked); i++) {
		ATF_CHECK_EQ_MSG(policy(HOLE_PA, asked[i], false), kernel[i],
		    "mapping, asked %d", asked[i]);
		ATF_CHECK_EQ_MSG(policy(HOLE_PA, asked[i], true), page[i],
		    "page, asked %d", asked[i]);
		/* RAM is asked for what it is, every way. */
		ATF_CHECK_EQ(policy(RAM_PA, asked[i], false), asked[i]);
		ATF_CHECK_EQ(policy(RAM_PA, asked[i], true), asked[i]);
		ATF_CHECK_EQ(policy(HIGH_RAM_PA, asked[i], false), asked[i]);
		ATF_CHECK_EQ(policy(HIGH_RAM_PA, asked[i], true), asked[i]);
	}
}

/* Asking again with the answer gives the answer: the policy is stable. */
ATF_TC_WITHOUT_HEAD(policy_is_stable);
ATF_TC_BODY(policy_is_stable, tc)
{
	static const int asked[] = { UC, WC, WB, DEV, BULK, OTHER };
	static const uint64_t pas[] = { HOLE_PA, RAM_PA, HIGH_RAM_PA };
	size_t i, j;
	int once, window_page;

	for (window_page = 0; window_page < 2; window_page++)
		for (i = 0; i < nitems(asked); i++)
			for (j = 0; j < nitems(pas); j++) {
				once = policy(pas[j], asked[i], window_page);
				ATF_CHECK_EQ(policy(pas[j], once, window_page),
				    once);
			}
}

/* The machine is claimed by the platform, or the knob is on; off is refused. */
ATF_TC_WITHOUT_HEAD(resolve_every_combination);
ATF_TC_BODY(resolve_every_combination, tc)
{
	static const enum arm64_pcie_enable knob[] = {
	    ARM64_PCIE_ENABLE_AUTO, ARM64_PCIE_ENABLE_OFF,
	    ARM64_PCIE_ENABLE_ON };
	struct arm64_pcie_resolved r;
	size_t i;
	int detected;

	for (detected = 0; detected < 2; detected++)
		for (i = 0; i < nitems(knob); i++) {
			r = arm64_pcie_device_mappings_resolve(detected != 0,
			    knob[i], true);
			ATF_CHECK_EQ(r.active, detected != 0 ||
			    knob[i] == ARM64_PCIE_ENABLE_ON);
			ATF_CHECK_EQ(r.refused, detected != 0 &&
			    knob[i] == ARM64_PCIE_ENABLE_OFF);
			ATF_CHECK(!r.unknown);
		}
}

/*
 * A Realm guest maps a device as non-secure shared: every Device attribute
 * does, the bulk one and the non-posted one among them, and no other.
 */
ATF_TC_WITHOUT_HEAD(device_attributes_are_the_three_device_ones);
ATF_TC_BODY(device_attributes_are_the_three_device_ones, tc)
{
	int attr;

	for (attr = 0; attr <= OTHER + 1; attr++)
		ATF_CHECK_EQ_MSG(arm64_pcie_is_device(&attrs, attr),
		    attr == DEV || attr == BULK || attr == NP, "attr %d", attr);
	ATF_CHECK(!arm64_pcie_is_device(&attrs, UC));
	ATF_CHECK(!arm64_pcie_is_device(&attrs, WC));
	ATF_CHECK(!arm64_pcie_is_device(&attrs, WB));
	ATF_CHECK(arm64_pcie_is_device(&attrs,
	    arm64_pcie_memattr_policy(&attrs, WC, false, false)));
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, range_boundaries);
	ATF_TP_ADD_TC(tp, no_ram_is_everything_a_window);
	ATF_TP_ADD_TC(tp, ram_map_of_any_size);
	ATF_TP_ADD_TC(tp, range_overflow);
	ATF_TP_ADD_TC(tp, policy_table);
	ATF_TP_ADD_TC(tp, policy_is_stable);
	ATF_TP_ADD_TC(tp, resolve_every_combination);
	ATF_TP_ADD_TC(tp, device_attributes_are_the_three_device_ones);
	return (atf_no_error());
}
