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

#include <dev/pci/pcie_device_mappings.h>

/* Distinct stand-ins for the attributes that the policy tells apart. */
#define	UC	1
#define	WC	2
#define	WB	3
#define	DEV	4
#define	BULK	5
#define	NP	6
#define	OTHER	7

static const struct pcie_attrs attrs = {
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

	return (pcie_memattr_policy(&attrs, attr,
	    pcie_in_ram(pa, PAGE, ram, NRAM), window_page));
}

ATF_TC_WITHOUT_HEAD(range_boundaries);
ATF_TC_BODY(range_boundaries, tc)
{

	ATF_CHECK(!pcie_in_ram(0x3ffff000UL, PAGE, ram, NRAM));
	ATF_CHECK(pcie_in_ram(0x3ffff000UL, 2 * PAGE, ram, NRAM));
	ATF_CHECK(pcie_in_ram(0x40000000UL, PAGE, ram, NRAM));
	ATF_CHECK(pcie_in_ram(0x7ffff000UL, PAGE, ram, NRAM));
	ATF_CHECK(!pcie_in_ram(0x80000000UL, PAGE, ram, NRAM));
	ATF_CHECK(pcie_in_ram(0x7ffff000UL, 2 * PAGE, ram, NRAM));
	ATF_CHECK(!pcie_in_ram(HOLE_PA, PAGE, ram, NRAM));
	ATF_CHECK(pcie_in_ram(HIGH_RAM_PA, PAGE, ram, NRAM));
	ATF_CHECK(!pcie_in_ram(UINT64_C(0x240000000), PAGE, ram, NRAM));
}

/* Nothing is RAM when the machine reports no RAM, and nothing is empty. */
ATF_TC_WITHOUT_HEAD(no_ram_is_everything_a_window);
ATF_TC_BODY(no_ram_is_everything_a_window, tc)
{

	ATF_CHECK(!pcie_in_ram(RAM_PA, PAGE, NULL, 0));
	ATF_CHECK(!pcie_in_ram(RAM_PA, PAGE, ram, 0));
	/* A start without an end is not a pair. */
	ATF_CHECK(!pcie_in_ram(RAM_PA, PAGE, ram, 1));
	/* An empty mapping overlaps nothing. */
	ATF_CHECK(!pcie_in_ram(RAM_PA, 0, ram, NRAM));
}

/* A RAM map of any size is looked at whole: the last range of many is found. */
ATF_TC_WITHOUT_HEAD(ram_map_of_any_size);
ATF_TC_BODY(ram_map_of_any_size, tc)
{
	/* One range for every 4 KiB of the lower gigabyte, with gaps. */
	enum { RANGES = 512 };
	static uint64_t many[RANGES * PCIE_RAM_RANGE_WORDS];
	u_int i;

	for (i = 0; i < RANGES; i++) {
		many[PCIE_RAM_RANGE_WORDS * i] = i * 2 * PAGE;
		many[PCIE_RAM_RANGE_WORDS * i + 1] = i * 2 * PAGE + PAGE;
	}
	for (i = 0; i < RANGES; i++) {
		ATF_CHECK(pcie_in_ram(i * 2 * PAGE, PAGE, many,
		    nitems(many)));
		ATF_CHECK(!pcie_in_ram(i * 2 * PAGE + PAGE, PAGE, many,
		    nitems(many)));
	}
}

ATF_TC_WITHOUT_HEAD(range_overflow);
ATF_TC_BODY(range_overflow, tc)
{
	static const uint64_t top[] = { UINT64_MAX - 0xfffUL, UINT64_MAX };

	/* A range that wraps past the top of the address space. */
	ATF_CHECK(pcie_in_ram(UINT64_MAX - 0x1ffUL, 0x1000, top, 2));
	ATF_CHECK(pcie_in_ram(0, UINT64_MAX, ram, NRAM));
	ATF_CHECK(!pcie_in_ram(UINT64_MAX - 0xfUL, 0x10, ram, NRAM));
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
	static const enum pcie_enable knob[] = {
	    PCIE_ENABLE_AUTO, PCIE_ENABLE_OFF,
	    PCIE_ENABLE_ON };
	struct pcie_resolved r;
	size_t i;
	int detected;

	for (detected = 0; detected < 2; detected++)
		for (i = 0; i < nitems(knob); i++) {
			r = pcie_device_mappings_resolve(detected != 0,
			    knob[i], true);
			ATF_CHECK_EQ(r.active, detected != 0 ||
			    knob[i] == PCIE_ENABLE_ON);
			ATF_CHECK_EQ(r.refused, detected != 0 &&
			    knob[i] == PCIE_ENABLE_OFF);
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
		ATF_CHECK_EQ_MSG(pcie_is_device(&attrs, attr),
		    attr == DEV || attr == BULK || attr == NP, "attr %d", attr);
	ATF_CHECK(!pcie_is_device(&attrs, UC));
	ATF_CHECK(!pcie_is_device(&attrs, WC));
	ATF_CHECK(!pcie_is_device(&attrs, WB));
	ATF_CHECK(pcie_is_device(&attrs,
	    pcie_memattr_policy(&attrs, WC, false, false)));
}

/* The range of an access that a test makes up, and the answer to "RAM?". */
static const uint64_t *ask_ram;
static u_int ask_nram;
static uint64_t ask_pa;
static u_int range_asked;

static bool
left_alone_by_ram(void *arg __unused)
{

	range_asked++;
	return (pcie_in_ram(ask_pa, PAGE, ask_ram, ask_nram));
}

/*
 * With the mappings off, which is every machine that no platform claims and
 * the knob does not force, every attribute asked for is the attribute used,
 * for a mapping and for a page, in RAM and out of it, and the range is not
 * looked at: this is the whole of what an architecture with no claimed
 * platform sees of the rule.
 */
ATF_TC_WITHOUT_HEAD(inactive_rule_is_identity);
ATF_TC_BODY(inactive_rule_is_identity, tc)
{
	static const uint64_t pas[] = { HOLE_PA, RAM_PA, HIGH_RAM_PA };
	int attr, window_page;
	size_t i;

	ask_ram = ram;
	ask_nram = NRAM;
	range_asked = 0;
	for (attr = 0; attr <= OTHER + 1; attr++)
		for (window_page = 0; window_page < 2; window_page++)
			for (i = 0; i < nitems(pas); i++) {
				ask_pa = pas[i];
				ATF_CHECK_EQ_MSG(pcie_memattr_decide(false,
				    &attrs, attr, window_page != 0,
				    left_alone_by_ram, NULL), attr,
				    "attr %d page %d", attr, window_page);
			}
	ATF_CHECK_EQ(range_asked, 0);
}

/*
 * A table in which the device attributes are all the one non-gathering
 * attribute, as on a machine whose architecture has a single such attribute:
 * uncacheable, write-combining and a write-back page of a window all come to
 * that one value, and RAM and a write-back mapping of the kernel's are left
 * alone.
 */
ATF_TC_WITHOUT_HEAD(collapsed_table_maps_wc_and_uc_to_the_one_device_attribute);
ATF_TC_BODY(collapsed_table_maps_wc_and_uc_to_the_one_device_attribute, tc)
{
	static const struct pcie_attrs one = { .uncacheable = UC,
	    .write_combining = WC, .write_back = WB, .device = UC,
	    .device_bulk = UC, .device_np = UC };

	ask_ram = ram;
	ask_nram = NRAM;
	ask_pa = HOLE_PA;
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, UC, false,
	    left_alone_by_ram, NULL), UC);
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, WC, false,
	    left_alone_by_ram, NULL), UC);
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, WB, true,
	    left_alone_by_ram, NULL), UC);
	/* A write-back mapping of the kernel's, and anything else, stays. */
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, WB, false,
	    left_alone_by_ram, NULL), WB);
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, OTHER, true,
	    left_alone_by_ram, NULL), OTHER);
	/* RAM, every way, stays as it was asked. */
	ask_pa = RAM_PA;
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, WC, false,
	    left_alone_by_ram, NULL), WC);
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, UC, true,
	    left_alone_by_ram, NULL), UC);
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, WB, true,
	    left_alone_by_ram, NULL), WB);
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
	ATF_TP_ADD_TC(tp, inactive_rule_is_identity);
	ATF_TP_ADD_TC(tp, collapsed_table_maps_wc_and_uc_to_the_one_device_attribute);
	return (atf_no_error());
}
