/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the change of the attribute of a range of the kernel's, one run
 * of pages at a time (pcie_change_attr.h): a made-up memory in which each page
 * is RAM or a window, and the rule of pcie_device_mappings.h, so that the
 * calls that the architecture's pmap would be made are the ones that are
 * counted.
 */

#include <sys/param.h>

#include <errno.h>
#include <stdint.h>

#include <atf-c.h>

#include <dev/pci/pcie_change_attr.h>
#include <dev/pci/pcie_device_mappings.h>

/* Every mapping of these tests can write, unless a test says it cannot. */
#define	ACC_RW	PCIE_ACCESS_READ_WRITE

/* Distinct stand-ins for the attributes that the policy tells apart. */
#define	UC	1
#define	WC	2
#define	WB	3
#define	DEV	4
#define	NP	5
#define	BULK	7

static const struct pcie_attrs attrs = {
	.uncacheable = UC, .write_combining = WC, .write_back = WB,
	.device = DEV, .device_bulk = BULK, .device_np = NP,
};

/* The kernel virtual address that the made-up memory starts at. */
#define	KVA_BASE	UINT64_C(0xffff000000000000)
/* The pages of the made-up memory: each one is RAM or a window. */
#define	PAGES		8
/* The made-up memory is mapped to these physical pages, in order. */
static const bool page_is_ram[PAGES] = { true, true, false, false, false,
    true, false, true };
/*
 * Physical pages of RAM are from RAM_BASE up to WINDOW_PA, as on a machine
 * whose RAM starts high; windows are at and above WINDOW_PA, and the address 0
 * is neither, so an address 0 taken for a window would be converted.
 */
#define	RAM_BASE	UINT64_C(0x40000000)
#define	WINDOW_PA	UINT64_C(0x100000000)
/* The page that is not mapped at all, when a test unmaps one. */
static u_int unmapped_page;
static bool some_unmapped;
/* The first window in the mixed range can start at physical zero. */
#define FIRST_WINDOW 2
static bool zero_window;
static bool keep_windows, captured_keep;
/* How many times the rule was asked about a page. */
static u_int rule_asked;

/* What the pmap was asked to change, in order. */
#define	CALLS_MAX	16
struct call {
	uint64_t	va;
	uint64_t	size;
	int		attr;
};
static struct call calls[CALLS_MAX];
static u_int ncalls;
/* The call that fails, counted from 1; 0 for none. */
static u_int failing_call, prepared;

/* The lock of the made-up pmap: held, and how many times it was taken. */
static int lock_held;
static u_int locks_taken;

static void
fake_lock(void)
{

	ATF_REQUIRE_EQ_MSG(lock_held, 0, "the lock is not recursive");
	lock_held = 1;
	locks_taken++;
}

static void
fake_unlock(void)
{

	ATF_REQUIRE_EQ_MSG(lock_held, 1, "released without being held");
	lock_held = 0;
}

static bool
fake_kextract(uint64_t va, uint64_t *pa)
{
	uint64_t page = (va - KVA_BASE) / PAGE_SIZE;

	ATF_CHECK_MSG(lock_held == 1, "kextract without the lock");
	if (page >= PAGES || (some_unmapped && page == unmapped_page))
		return (false);
	if (zero_window && page == FIRST_WINDOW)
		*pa = 0;
	else
		*pa = (page_is_ram[page] ? RAM_BASE : WINDOW_PA) +
		    page * PAGE_SIZE;
	return (true);
}

static void
fake_snapshot(void)
{

	ATF_CHECK_EQ(lock_held, 1);
	captured_keep = keep_windows;
}

static int
fake_rule(uint64_t pa, int attr)
{

	ATF_CHECK_MSG(lock_held == 1, "the rule asked without the lock");
	rule_asked++;
	if (captured_keep)
		return (attr);
	return (pcie_memattr_policy(&attrs, attr, ACC_RW, pa >= RAM_BASE &&
	    pa < WINDOW_PA, false));
}

static int
fake_change(uint64_t va, uint64_t size, int attr, bool prepare)
{

	ATF_CHECK_MSG(lock_held == 1, "change without the lock");
	if (prepare) {
		ATF_CHECK_EQ(ncalls, 0);
		keep_windows = false;
		return (++prepared == failing_call ? EINVAL : 0);
	}
	ATF_REQUIRE(ncalls < CALLS_MAX);
	calls[ncalls].va = va;
	calls[ncalls].size = size;
	calls[ncalls].attr = attr;
	ncalls++;
	return (0);
}

static const struct pcie_change_ops ops = { .lock = fake_lock,
    .unlock = fake_unlock, .kextract = fake_kextract,
    .snapshot = fake_snapshot, .page_attr = fake_rule, .change = fake_change };

static void
reset(void)
{

	ncalls = 0;
	lock_held = 0;
	locks_taken = 0;
	failing_call = prepared = 0;
	some_unmapped = false;
	zero_window = false;
	keep_windows = captured_keep = false;
	rule_asked = 0;
}

static int
change(uint64_t first_page, uint64_t npages, int attr)
{

	return (pcie_change_locked(&ops, true,
	    KVA_BASE + first_page * PAGE_SIZE, npages * PAGE_SIZE, attr));
}

#define	CHECK_CALL(i, first_page, npages, want)				\
	do {								\
		ATF_CHECK_EQ_MSG(calls[i].va, KVA_BASE +		\
		    (first_page) * PAGE_SIZE, "call %d va", (int)(i));	\
		ATF_CHECK_EQ_MSG(calls[i].size, (npages) * PAGE_SIZE,	\
		    "call %d size", (int)(i));				\
		ATF_CHECK_EQ_MSG(calls[i].attr, (want),			\
		    "call %d attr", (int)(i));				\
	} while (0)

/* A range of RAM only is one change, with the attribute that was asked. */
ATF_TC_WITHOUT_HEAD(ram_only_is_one_change_as_asked);
ATF_TC_BODY(ram_only_is_one_change_as_asked, tc)
{

	reset();
	ATF_CHECK_EQ(change(0, 2, WC), 0);
	ATF_REQUIRE_EQ(ncalls, 1);
	CHECK_CALL(0, 0, 2, WC);
}

/* A range of windows only is one change, with the attribute of the rule. */
ATF_TC_WITHOUT_HEAD(window_only_is_one_change_as_the_rule_says);
ATF_TC_BODY(window_only_is_one_change_as_the_rule_says, tc)
{

	reset();
	ATF_CHECK_EQ(change(2, 3, WC), 0);
	ATF_REQUIRE_EQ(ncalls, 1);
	CHECK_CALL(0, 2, 3, BULK);
	reset();
	ATF_CHECK_EQ(change(2, 3, UC), 0);
	ATF_REQUIRE_EQ(ncalls, 1);
	CHECK_CALL(0, 2, 3, BULK);
}

/* RAM, windows and RAM again are three changes, each as it should be. */
ATF_TC_WITHOUT_HEAD(mixed_range_is_changed_in_parts);
ATF_TC_BODY(mixed_range_is_changed_in_parts, tc)
{

	reset();
	ATF_CHECK_EQ(change(0, PAGES, WC), 0);
	ATF_REQUIRE_EQ(ncalls, 5);
	CHECK_CALL(0, 0, 2, WC);
	CHECK_CALL(1, 2, 3, BULK);
	CHECK_CALL(2, 5, 1, WC);
	CHECK_CALL(3, 6, 1, BULK);
	CHECK_CALL(4, 7, 1, WC);
}

/* The owner drops a kept range between preparation and application. */
ATF_TC_WITHOUT_HEAD(one_policy_snapshot_for_both_passes);
ATF_TC_BODY(one_policy_snapshot_for_both_passes, tc)
{

	reset();
	keep_windows = true;
	ATF_CHECK_EQ(change(0, PAGES, WC), 0);
	ATF_CHECK(!keep_windows);
	ATF_REQUIRE_EQ(ncalls, 1);
	CHECK_CALL(0, 0, PAGES, WC);
}

ATF_TC_WITHOUT_HEAD(mapped_zero_still_splits_the_range);
ATF_TC_BODY(mapped_zero_still_splits_the_range, tc)
{

	reset();
	zero_window = true;
	ATF_CHECK_EQ(change(0, FIRST_WINDOW + 1, WC), 0);
	ATF_REQUIRE_EQ(ncalls, 2);
	CHECK_CALL(0, 0, FIRST_WINDOW, WC);
	CHECK_CALL(1, FIRST_WINDOW, 1, BULK);
}

ATF_TC_WITHOUT_HEAD(direct_map_hole_at_window_boundary);
ATF_TC_BODY(direct_map_hole_at_window_boundary, tc)
{

	reset();
	some_unmapped = true;
	unmapped_page = FIRST_WINDOW;
	ATF_CHECK_EQ(change(0, PAGES, WC), EINVAL);
	ATF_CHECK_EQ(ncalls, 0);
	ATF_CHECK_EQ(lock_held, 0);
}

ATF_TC_WITHOUT_HEAD(later_run_refused_before_any_write);
ATF_TC_BODY(later_run_refused_before_any_write, tc)
{

	reset();
	failing_call = 2;
	ATF_CHECK_EQ(change(0, PAGES, WC), EINVAL);
	ATF_CHECK_EQ(ncalls, 0);
	ATF_CHECK_EQ(lock_held, 0);
}

/* An attribute that the rule never changes is one change, whatever the pages. */
ATF_TC_WITHOUT_HEAD(unchanged_attribute_is_one_change);
ATF_TC_BODY(unchanged_attribute_is_one_change, tc)
{

	reset();
	ATF_CHECK_EQ(change(0, PAGES, NP), 0);
	ATF_REQUIRE_EQ(ncalls, 1);
	CHECK_CALL(0, 0, PAGES, NP);
}

/* An address that is not on a page boundary is changed as whole pages. */
ATF_TC_WITHOUT_HEAD(unaligned_range_is_changed_as_whole_pages);
ATF_TC_BODY(unaligned_range_is_changed_as_whole_pages, tc)
{

	reset();
	/* From the middle of page 1 to the middle of page 3. */
	ATF_CHECK_EQ(pcie_change_locked(&ops, true, KVA_BASE + PAGE_SIZE +
	    PAGE_SIZE / 2, 2 * PAGE_SIZE, WC), 0);
	ATF_REQUIRE_EQ(ncalls, 2);
	CHECK_CALL(0, 1, 1, WC);
	CHECK_CALL(1, 2, 2, BULK);
}

/* The first change that fails ends it, with its error. */
ATF_TC_WITHOUT_HEAD(a_failing_change_ends_the_walk);
ATF_TC_BODY(a_failing_change_ends_the_walk, tc)
{

	reset();
	failing_call = 2;
	ATF_CHECK_EQ(change(0, PAGES, WC), EINVAL);
	ATF_CHECK_EQ(prepared, 2);
	ATF_CHECK_EQ(ncalls, 0);
}

/* Missing translations refuse the entire request, even after a ready run. */
ATF_TC_WITHOUT_HEAD(unmapped_page_refuses_the_whole_range_first);
ATF_TC_BODY(unmapped_page_refuses_the_whole_range_first, tc)
{

	reset();
	some_unmapped = true;
	unmapped_page = PAGES - 1;
	ATF_CHECK_EQ(change(0, PAGES, UC), EINVAL);
	ATF_CHECK(prepared > 0);
	ATF_CHECK_EQ(ncalls, 0);
}

ATF_TC_WITHOUT_HEAD(a_range_that_is_not_mapped_never_asks_the_rule);
ATF_TC_BODY(a_range_that_is_not_mapped_never_asks_the_rule, tc)
{

	reset();
	ATF_CHECK_EQ(change(PAGES, PAGES, UC), EINVAL);
	ATF_CHECK_EQ(rule_asked, 0);
	ATF_CHECK_EQ(ncalls, 0);
}

/* Keep the empty request, but refuse overflow before any lookup. */
ATF_TC_WITHOUT_HEAD(empty_and_wrapping_ranges_are_given_as_they_are);
ATF_TC_BODY(empty_and_wrapping_ranges_are_given_as_they_are, tc)
{

	reset();
	ATF_CHECK_EQ(pcie_change_locked(&ops, true, KVA_BASE, 0, WC), 0);
	ATF_REQUIRE_EQ(ncalls, 1);
	CHECK_CALL(0, 0, 0, WC);
	reset();
	ATF_CHECK_EQ(pcie_change_locked(&ops, true, UINT64_MAX - PAGE_SIZE,
	    2 * PAGE_SIZE, WC), EINVAL);
	ATF_CHECK_EQ(ncalls, 0);
	ATF_CHECK_EQ(rule_asked, 0);
}

/*
 * The change is atomic as the stock one is: the lock is taken once, and held
 * across the look at each page and every run, so that no page can move between
 * the decision from its physical address and the change that follows it.  A
 * range of several runs takes it once, and releases it when it is done.
 */
ATF_TC_WITHOUT_HEAD(the_lock_is_held_across_the_look_and_every_run);
ATF_TC_BODY(the_lock_is_held_across_the_look_and_every_run, tc)
{

	reset();
	ATF_CHECK_EQ(change(0, PAGES, WC), 0);
	ATF_CHECK(ncalls > 1);
	ATF_CHECK_EQ(locks_taken, 1U);
	ATF_CHECK_EQ(lock_held, 0);
}

/* Without the rule the range is one change, as it always was, and locked. */
ATF_TC_WITHOUT_HEAD(without_the_rule_the_range_is_one_locked_change);
ATF_TC_BODY(without_the_rule_the_range_is_one_locked_change, tc)
{

	reset();
	ATF_CHECK_EQ(pcie_change_locked(&ops, false, KVA_BASE,
	    PAGES * PAGE_SIZE, WC), 0);
	ATF_REQUIRE_EQ(ncalls, 1);
	CHECK_CALL(0, 0, PAGES, WC);
	ATF_CHECK_EQ(rule_asked, 0);
	ATF_CHECK_EQ(locks_taken, 1U);
	ATF_CHECK_EQ(lock_held, 0);
}

/* A run that fails ends the change, and the lock is released all the same. */
ATF_TC_WITHOUT_HEAD(a_failing_run_releases_the_lock);
ATF_TC_BODY(a_failing_run_releases_the_lock, tc)
{

	reset();
	failing_call = 2;
	ATF_CHECK_EQ(change(0, PAGES, WC), EINVAL);
	ATF_CHECK_EQ(locks_taken, 1U);
	ATF_CHECK_EQ(lock_held, 0);
}

#define	ADD_CHANGE_TEST(name)	ATF_TP_ADD_TC(tp, name)

ATF_TP_ADD_TCS(tp)
{

	ADD_CHANGE_TEST(ram_only_is_one_change_as_asked);
	ADD_CHANGE_TEST(window_only_is_one_change_as_the_rule_says);
	ADD_CHANGE_TEST(mixed_range_is_changed_in_parts);
	ADD_CHANGE_TEST(one_policy_snapshot_for_both_passes);
	ADD_CHANGE_TEST(mapped_zero_still_splits_the_range);
	ADD_CHANGE_TEST(direct_map_hole_at_window_boundary);
	ADD_CHANGE_TEST(later_run_refused_before_any_write);
	ADD_CHANGE_TEST(unchanged_attribute_is_one_change);
	ADD_CHANGE_TEST(unaligned_range_is_changed_as_whole_pages);
	ADD_CHANGE_TEST(a_failing_change_ends_the_walk);
	ADD_CHANGE_TEST(unmapped_page_refuses_the_whole_range_first);
	ADD_CHANGE_TEST(a_range_that_is_not_mapped_never_asks_the_rule);
	ADD_CHANGE_TEST(empty_and_wrapping_ranges_are_given_as_they_are);
	ADD_CHANGE_TEST(the_lock_is_held_across_the_look_and_every_run);
	ADD_CHANGE_TEST(without_the_rule_the_range_is_one_locked_change);
	ADD_CHANGE_TEST(a_failing_run_releases_the_lock);
	return (atf_no_error());
}
