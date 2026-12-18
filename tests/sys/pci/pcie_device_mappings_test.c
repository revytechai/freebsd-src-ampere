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

/* Every mapping of these tests can write, unless a test says it cannot. */
#define	ACC_RW	PCIE_ACCESS_READ_WRITE

/* Distinct stand-ins for the attributes that the policy tells apart. */
#define	UC	1
#define	WC	2
#define	WB	3
#define	DEV	4
#define	NP	5
#define	OTHER	6
#define	BULK	7

static const struct pcie_attrs attrs = {
	.uncacheable = UC,
	.write_combining = WC,
	.write_back = WB,
	.device = DEV,
	.device_bulk = BULK,
	.device_np = NP,
	.window_read = UC,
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
policy_access(uint64_t pa, int attr, enum pcie_mapping_access access,
    bool window_page)
{

	return (pcie_memattr_policy(&attrs, attr, access,
	    pcie_in_ram(pa, PAGE, ram, NRAM), window_page));
}

static int
policy(uint64_t pa, int attr, bool window_page)
{

	return (policy_access(pa, attr, ACC_RW, window_page));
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
 * is the bulk Device attribute, which the kernel emulates, and so is a
 * write-combining window for a mapping that can write; Device stays, the
 * strict one; write-back is the bulk attribute for a page of a window only; and
 * everything else stays.
 */
ATF_TC_WITHOUT_HEAD(policy_table);
ATF_TC_BODY(policy_table, tc)
{
	/* What is asked for, and what a mapping and a page make of it. */
	static const int asked[] = { UC, WC, WB, DEV, OTHER };
	static const int kernel[] = { BULK, BULK, WB, DEV, OTHER };
	static const int page[] = { BULK, BULK, BULK, DEV, OTHER };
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
	static const int asked[] = { UC, WC, WB, DEV, OTHER };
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


/*
 * The rule is the same on every architecture: the same asks for the same
 * window get the same class of mapping from the table of arm64, which has six
 * attributes, and from the table of amd64, which has three and in which
 * uncacheable stands for every Device one.  A class is whether the result is
 * one of the table's Device attributes; the gathering ones, write-combining
 * and write-back, are not, whatever the architecture calls them.  This is why
 * the two pmaps may apply the rule at the layers they have, as long as they
 * apply it at the same one.
 */
ATF_TC_WITHOUT_HEAD(both_architectures_decide_the_same_class_of_mapping);
ATF_TC_BODY(both_architectures_decide_the_same_class_of_mapping, tc)
{
	static const struct pcie_attrs six = { .uncacheable = UC,
	    .write_combining = WC, .write_back = WB, .device = DEV,
	    .device_bulk = BULK, .device_np = NP, .window_read = UC };
	static const struct pcie_attrs three = { .uncacheable = UC,
	    .write_combining = WC, .write_back = WB, .device = UC,
	    .device_bulk = UC, .device_np = UC, .window_read = UC };
	/* What each architecture calls what is asked: Device is uncacheable on amd64. */
	static const int asked[][2] = { { UC, UC }, { WC, WC }, { WB, WB },
	    { DEV, UC }, { NP, UC }, { OTHER, OTHER } };
	size_t i;
	int window_page;
	int a6, a3;

	/* RAM is left as it was asked, on both. */
	for (i = 0; i < nitems(asked); i++) {
		ATF_CHECK_EQ(pcie_memattr_policy(&six, asked[i][0], ACC_RW,
		    true, false), asked[i][0]);
		ATF_CHECK_EQ(pcie_memattr_policy(&three, asked[i][1], ACC_RW,
		    true, false), asked[i][1]);
	}
	for (i = 0; i < nitems(asked); i++)
		for (window_page = 0; window_page < 2; window_page++) {
			a6 = pcie_memattr_policy(&six, asked[i][0], ACC_RW,
			    false, window_page != 0);
			a3 = pcie_memattr_policy(&three, asked[i][1], ACC_RW,
			    false, window_page != 0);
			ATF_CHECK_EQ_MSG((a6 == six.device ||
			    a6 == six.device_bulk || a6 == six.device_np),
			    (a3 == three.device),
			    "ask %zu page %d", i, window_page);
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
				    &attrs, attr, ACC_RW, window_page != 0,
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
	    .device_bulk = UC, .device_np = UC, .window_read = UC };

	ask_ram = ram;
	ask_nram = NRAM;
	ask_pa = HOLE_PA;
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, UC, ACC_RW, false,
	    left_alone_by_ram, NULL), UC);
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, WC, ACC_RW, false,
	    left_alone_by_ram, NULL), UC);
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, WB, ACC_RW, true,
	    left_alone_by_ram, NULL), UC);
	/* A write-back mapping of the kernel's, and anything else, stays. */
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, WB, ACC_RW, false,
	    left_alone_by_ram, NULL), WB);
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, OTHER, ACC_RW, true,
	    left_alone_by_ram, NULL), OTHER);
	/* RAM, every way, stays as it was asked. */
	ask_pa = RAM_PA;
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, WC, ACC_RW, false,
	    left_alone_by_ram, NULL), WC);
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, UC, ACC_RW, true,
	    left_alone_by_ram, NULL), UC);
	ATF_CHECK_EQ(pcie_memattr_decide(true, &one, WB, ACC_RW, true,
	    left_alone_by_ram, NULL), WB);
}

/*
 * The access column of the rule: a mapping that cannot write a window asked
 * as write-combining gets the architecture's read attribute, and nothing
 * else changes with the access.
 */
ATF_TC_WITHOUT_HEAD(read_only_window_gets_the_read_attribute);
ATF_TC_BODY(read_only_window_gets_the_read_attribute, tc)
{

	ATF_CHECK_EQ(policy_access(HOLE_PA, WC, PCIE_ACCESS_READ_ONLY, false),
	    attrs.window_read);
	ATF_CHECK_EQ(policy_access(HOLE_PA, WC, PCIE_ACCESS_READ_ONLY, true),
	    attrs.window_read);
	/* And it is not the bulk attribute that a mapping that can write gets. */
	ATF_CHECK(attrs.window_read != attrs.device_bulk);
}

ATF_TC_WITHOUT_HEAD(read_write_window_gets_device_bulk);
ATF_TC_BODY(read_write_window_gets_device_bulk, tc)
{

	ATF_CHECK_EQ(policy_access(HOLE_PA, WC, PCIE_ACCESS_READ_WRITE, false),
	    BULK);
	ATF_CHECK_EQ(policy_access(HOLE_PA, WC, PCIE_ACCESS_READ_WRITE, true),
	    BULK);
}

/* A register mapping is never given the read attribute, whatever its access. */
ATF_TC_WITHOUT_HEAD(read_only_register_gets_the_bulk_attribute);
ATF_TC_BODY(read_only_register_gets_the_bulk_attribute, tc)
{
	static const int asked[] = { UC, WB, DEV, OTHER };
	static const int kernel[] = { BULK, WB, DEV, OTHER };
	static const int page[] = { BULK, BULK, DEV, OTHER };
	size_t i;

	for (i = 0; i < nitems(asked); i++) {
		ATF_CHECK_EQ_MSG(policy_access(HOLE_PA, asked[i],
		    PCIE_ACCESS_READ_ONLY, false), kernel[i],
		    "mapping, asked %d", asked[i]);
		ATF_CHECK_EQ_MSG(policy_access(HOLE_PA, asked[i],
		    PCIE_ACCESS_READ_ONLY, true), page[i],
		    "page, asked %d", asked[i]);
	}
}

/* RAM is asked for what it is, for either access. */
ATF_TC_WITHOUT_HEAD(read_only_ram_stays_as_asked);
ATF_TC_BODY(read_only_ram_stays_as_asked, tc)
{
	static const int asked[] = { UC, WC, WB, DEV, OTHER };
	size_t i;

	for (i = 0; i < nitems(asked); i++) {
		ATF_CHECK_EQ(policy_access(RAM_PA, asked[i],
		    PCIE_ACCESS_READ_ONLY, true), asked[i]);
		ATF_CHECK_EQ(policy_access(HIGH_RAM_PA, asked[i],
		    PCIE_ACCESS_READ_ONLY, false), asked[i]);
	}
}

/* A table with one non-gathering attribute has no read speed to win. */
ATF_TC_WITHOUT_HEAD(read_only_is_identity_on_a_collapsed_table);
ATF_TC_BODY(read_only_is_identity_on_a_collapsed_table, tc)
{
	static const struct pcie_attrs one = { .uncacheable = UC,
	    .write_combining = WC, .write_back = WB, .device = UC,
	    .device_bulk = UC, .device_np = UC, .window_read = UC };
	static const int asked[] = { UC, WC, WB, OTHER };
	size_t i;
	int w;

	for (i = 0; i < nitems(asked); i++)
		for (w = 0; w < 2; w++)
			ATF_CHECK_EQ(pcie_memattr_policy(&one, asked[i],
			    PCIE_ACCESS_READ_ONLY, false, w != 0),
			    pcie_memattr_policy(&one, asked[i],
			    PCIE_ACCESS_READ_WRITE, false, w != 0));
}

/*
 * The invariant that the pmaps rest on: the read attribute never goes to a
 * mapping that can write.  Its own table, in which the read attribute is a
 * value that no other attribute has, so that it cannot be mistaken.
 */
ATF_TC_WITHOUT_HEAD(read_attribute_never_goes_to_a_mapping_that_can_write);
ATF_TC_BODY(read_attribute_never_goes_to_a_mapping_that_can_write, tc)
{
	enum { READ_VIEW = 8 };
	static const struct pcie_attrs own = { .uncacheable = UC,
	    .write_combining = WC, .write_back = WB, .device = DEV,
	    .device_bulk = BULK, .device_np = NP, .window_read = READ_VIEW };
	int attr, w;

	for (attr = 0; attr <= READ_VIEW + 1; attr++)
		for (w = 0; w < 2; w++)
			ATF_CHECK(pcie_memattr_policy(&own, attr, ACC_RW,
			    false, w != 0) != READ_VIEW || attr == READ_VIEW);
}

/*
 * A machine whose RAM map is empty never has the rule in effect: with no RAM
 * to leave alone, it would take the kernel's own memory for a window.
 */
ATF_TC_WITHOUT_HEAD(no_ram_map_keeps_the_rule_off);
ATF_TC_BODY(no_ram_map_keeps_the_rule_off, tc)
{

	ATF_CHECK(!pcie_device_mappings_usable(true, 0));
	ATF_CHECK(!pcie_device_mappings_usable(false, 0));
	ATF_CHECK(pcie_device_mappings_usable(true, 1));
	ATF_CHECK(!pcie_device_mappings_usable(false, 1));
}

/* The two readings of a mapping's permission. */
ATF_TC_WITHOUT_HEAD(access_follows_the_permission);
ATF_TC_BODY(access_follows_the_permission, tc)
{

	ATF_CHECK_EQ(pcie_access_of(false), PCIE_ACCESS_READ_ONLY);
	ATF_CHECK_EQ(pcie_access_of(true), PCIE_ACCESS_READ_WRITE);
}

/* The test cases of this program, once; the registration is made from them. */
#define	TEST_CASES(X)					\
	X(range_boundaries) \
	X(no_ram_is_everything_a_window) \
	X(ram_map_of_any_size) \
	X(range_overflow) \
	X(policy_table) \
	X(policy_is_stable) \
	X(both_architectures_decide_the_same_class_of_mapping) \
	X(resolve_every_combination) \
	X(inactive_rule_is_identity) \
	X(collapsed_table_maps_wc_and_uc_to_the_one_device_attribute) \
	X(read_only_window_gets_the_read_attribute) \
	X(read_write_window_gets_device_bulk) \
	X(read_only_register_gets_the_bulk_attribute) \
	X(read_only_ram_stays_as_asked) \
	X(read_only_is_identity_on_a_collapsed_table) \
	X(read_attribute_never_goes_to_a_mapping_that_can_write) \
	X(no_ram_map_keeps_the_rule_off) \
	X(access_follows_the_permission)

#define	REGISTER(name)	ATF_TP_ADD_TC(tp, name);

ATF_TP_ADD_TCS(tp)
{

	TEST_CASES(REGISTER)
	return (atf_no_error());
}
