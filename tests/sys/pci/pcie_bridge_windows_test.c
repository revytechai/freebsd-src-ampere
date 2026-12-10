/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the per-bridge opt-out (pcie_bridge_windows.h): which bridge keeps
 * its windows, the windows made whole pages, the table that is full, the keep
 * that is all or nothing, and the give back of one bridge that leaves the
 * windows of another alone.  The windows here are the tests' own: nothing of
 * a machine is a constant of the code.
 */

#include <sys/param.h>

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <atf-c.h>

#include <dev/pci/pcie_bridge_windows.h>
#include <dev/pci/pcie_device_mappings.h>

/* The windows of the made-up bridges: inclusive ends, as the firmware says. */
#define	WIN_A_MIN	UINT64_C(0x4000000000)
#define	WIN_A_MAX	UINT64_C(0x400fffffff)
#define	WIN_B_MIN	UINT64_C(0x4010000000)
#define	WIN_B_MAX	UINT64_C(0x401fffffff)
#define	WIN_C_MIN	UINT64_C(0x5000000000)
#define	WIN_C_MAX	UINT64_C(0x50ffffffff)

/* Which bridge keeps its windows: only on a claimed machine, as asked. */
ATF_TC_WITHOUT_HEAD(only_a_claimed_machine_and_an_as_asked_bridge_keeps);
ATF_TC_BODY(only_a_claimed_machine_and_an_as_asked_bridge_keeps, tc)
{

	ATF_CHECK(pcie_bridge_wants_keep(true, PCIE_WINDOWS_AS_ASKED));
	ATF_CHECK(!pcie_bridge_wants_keep(true, PCIE_WINDOWS_DEVICE));
	/* A machine that only the knob turned on: every bridge is the rule's. */
	ATF_CHECK(!pcie_bridge_wants_keep(false, PCIE_WINDOWS_AS_ASKED));
	ATF_CHECK(!pcie_bridge_wants_keep(false, PCIE_WINDOWS_DEVICE));
}

/*
 * A window of the tests, as the firmware gives one: its inclusive end becomes
 * a length, and the translation is none; the answer must be that it was added.
 */
#define	ADD(w, min, max)						\
	(pcie_bridge_windows_add((w), (min), (max) - (min) + 1, 0) ==	\
	    PCIE_BRIDGE_WINDOW_ADDED)

/* A window is made whole pages, outward, with its end taken as inclusive. */
ATF_TC_WITHOUT_HEAD(a_window_is_made_whole_pages_outward);
ATF_TC_BODY(a_window_is_made_whole_pages_outward, tc)
{
	struct pcie_bridge_windows w = { .n = 0 };

	ATF_CHECK(ADD(&w, WIN_A_MIN, WIN_A_MAX));
	ATF_CHECK_EQ(w.range[0].start, WIN_A_MIN);
	ATF_CHECK_EQ(w.range[0].size, WIN_A_MAX - WIN_A_MIN + 1);
	/* Inside a page at both ends: the page that holds each end is kept. */
	ATF_CHECK(ADD(&w, WIN_B_MIN + 0x10, WIN_B_MAX - 0x10));
	ATF_CHECK_EQ(w.range[1].start, WIN_B_MIN);
	ATF_CHECK_EQ(w.range[1].start + w.range[1].size, WIN_B_MAX + 1);
	/* A window of one byte is one page. */
	ATF_CHECK(ADD(&w, WIN_C_MIN + 5, WIN_C_MIN + 5));
	ATF_CHECK_EQ(w.range[2].start, WIN_C_MIN);
	ATF_CHECK_EQ(w.range[2].size, (uint64_t)PCIE_KEPT_GRANULE);
	ATF_CHECK_EQ(w.n, 3);
}

/*
 * The window is where the CPU sees it: the start on the bridge's side plus the
 * translation of the descriptor.  The range that is kept is the translated
 * one, and the untranslated one is not touched.
 */
ATF_TC_WITHOUT_HEAD(a_window_is_kept_where_the_cpu_sees_it);
ATF_TC_BODY(a_window_is_kept_where_the_cpu_sees_it, tc)
{
	struct pcie_bridge_windows w = { .n = 0 };
	const uint64_t bus_min = UINT64_C(0x80000000);
	const uint64_t translation = UINT64_C(0x4000000000);
	const uint64_t length = UINT64_C(0x10000000);

	ATF_CHECK_EQ(pcie_bridge_windows_add(&w, bus_min, length, translation),
	    PCIE_BRIDGE_WINDOW_ADDED);
	ATF_CHECK_EQ(w.range[0].start, bus_min + translation);
	ATF_CHECK_EQ(w.range[0].size, length);
}

/* Placeholders of the firmware with no length are skipped, and take no room. */
ATF_TC_WITHOUT_HEAD(a_window_with_no_length_is_skipped);
ATF_TC_BODY(a_window_with_no_length_is_skipped, tc)
{
	struct pcie_bridge_windows w = { .n = 0 };
	u_int i;

	for (i = 0; i < PCIE_BRIDGE_WINDOWS_MAX + 2; i++)
		ATF_CHECK_EQ(pcie_bridge_windows_add(&w, 0, 0, 0),
		    PCIE_BRIDGE_WINDOW_EMPTY);
	ATF_CHECK_EQ(w.n, 0);
	ATF_CHECK(ADD(&w, WIN_A_MIN, WIN_A_MAX));
}

/* A window that wraps or reaches the top of the space is invalid, not full. */
ATF_TC_WITHOUT_HEAD(windows_that_cannot_be_kept_are_refused);
ATF_TC_BODY(windows_that_cannot_be_kept_are_refused, tc)
{
	struct pcie_bridge_windows w = { .n = 0 };

	/* Ends at the end of the address space. */
	ATF_CHECK_EQ(pcie_bridge_windows_add(&w, WIN_A_MIN, UINT64_MAX, 0),
	    PCIE_BRIDGE_WINDOW_INVALID);
	ATF_CHECK_EQ(pcie_bridge_windows_add(&w, UINT64_MAX - 1, 2, 0),
	    PCIE_BRIDGE_WINDOW_INVALID);
	/* The start and the translation wrap; so do the start and the length. */
	ATF_CHECK_EQ(pcie_bridge_windows_add(&w, UINT64_MAX - 0xfff,
	    0x1000, 0x2000), PCIE_BRIDGE_WINDOW_INVALID);
	ATF_CHECK_EQ(pcie_bridge_windows_add(&w, WIN_A_MIN, UINT64_MAX -
	    WIN_A_MIN + 2, 0), PCIE_BRIDGE_WINDOW_INVALID);
	ATF_CHECK_EQ(w.n, 0);
}

/* A table that is full says so, and then refuses the next, whatever it is. */
ATF_TC_WITHOUT_HEAD(a_ninth_window_finds_the_table_full);
ATF_TC_BODY(a_ninth_window_finds_the_table_full, tc)
{
	struct pcie_bridge_windows w = { .n = 0 };
	u_int i;

	for (i = 0; i < PCIE_BRIDGE_WINDOWS_MAX; i++)
		ATF_CHECK(pcie_bridge_windows_add(&w, WIN_A_MIN + i *
		    UINT64_C(0x10000000), 0x1000, 0) == PCIE_BRIDGE_WINDOW_ADDED);
	ATF_CHECK_EQ(pcie_bridge_windows_add(&w, WIN_C_MIN, 0x1000, 0),
	    PCIE_BRIDGE_WINDOW_FULL);
	ATF_CHECK_EQ(w.n, PCIE_BRIDGE_WINDOWS_MAX);
}

/* The made-up kept table: every call is counted, one can be made to fail. */
static struct pcie_kept kept;
static u_int fail_at;	/* the keep that fails, counted from 1; 0 for none */
static u_int keeps;

static int
fake_keep(uint64_t pa, uint64_t size)
{
	enum pcie_kept_result r;

	if (++keeps == fail_at)
		return (ENOSPC);
	r = pcie_kept_add(&kept, pa, size);
	return (pcie_kept_errno(r));
}

static int
fake_release(uint64_t pa, uint64_t size)
{

	return (pcie_kept_errno(pcie_kept_remove(&kept, pa, size)));
}

static void
reset(void)
{

	memset(&kept, 0, sizeof(kept));
	fail_at = 0;
	keeps = 0;
}

/* A kept window is left alone by the rule, and the bytes beside it are not. */
ATF_TC_WITHOUT_HEAD(kept_windows_are_left_alone_and_nothing_else);
ATF_TC_BODY(kept_windows_are_left_alone_and_nothing_else, tc)
{
	struct pcie_bridge_windows w = { .n = 0 };

	reset();
	ATF_REQUIRE(ADD(&w, WIN_A_MIN, WIN_A_MAX));
	ATF_REQUIRE(ADD(&w, WIN_C_MIN, WIN_C_MAX));
	ATF_CHECK_EQ(pcie_bridge_windows_keep(&w, fake_keep, fake_release), 0);
	ATF_CHECK(w.kept);
	ATF_CHECK(pcie_kept_overlaps_stoppable(&kept, WIN_A_MIN, 0x1000, NULL,
	    NULL));
	ATF_CHECK(pcie_kept_overlaps_stoppable(&kept, WIN_A_MAX - 0xfff, 0x1000,
	    NULL, NULL));
	ATF_CHECK(pcie_kept_overlaps_stoppable(&kept, WIN_C_MIN + 0x1000,
	    0x1000, NULL, NULL));
	/* The window between the two is another bridge's, and is not kept. */
	ATF_CHECK(!pcie_kept_overlaps_stoppable(&kept, WIN_B_MIN, 0x1000, NULL,
	    NULL));
}

/* A bridge keeps all its windows or none: a refusal gives back what was kept. */
ATF_TC_WITHOUT_HEAD(a_refused_window_gives_back_the_others);
ATF_TC_BODY(a_refused_window_gives_back_the_others, tc)
{
	struct pcie_bridge_windows w = { .n = 0 };

	reset();
	ATF_REQUIRE(ADD(&w, WIN_A_MIN, WIN_A_MAX));
	ATF_REQUIRE(ADD(&w, WIN_B_MIN, WIN_B_MAX));
	ATF_REQUIRE(ADD(&w, WIN_C_MIN, WIN_C_MAX));
	fail_at = 3;
	ATF_CHECK_EQ(pcie_bridge_windows_keep(&w, fake_keep, fake_release),
	    ENOSPC);
	ATF_CHECK(!w.kept);
	ATF_CHECK_EQ(pcie_kept_count(&kept), 0);
	ATF_CHECK(!pcie_kept_overlaps_stoppable(&kept, WIN_A_MIN, 0x1000, NULL,
	    NULL));
}

/* Several bridges: giving one back leaves the windows of the others kept. */
ATF_TC_WITHOUT_HEAD(giving_back_one_bridge_leaves_the_others);
ATF_TC_BODY(giving_back_one_bridge_leaves_the_others, tc)
{
	struct pcie_bridge_windows a = { .n = 0 }, b = { .n = 0 };

	reset();
	ATF_REQUIRE(ADD(&a, WIN_A_MIN, WIN_A_MAX));
	ATF_REQUIRE(ADD(&b, WIN_C_MIN, WIN_C_MAX));
	ATF_CHECK_EQ(pcie_bridge_windows_keep(&a, fake_keep, fake_release), 0);
	ATF_CHECK_EQ(pcie_bridge_windows_keep(&b, fake_keep, fake_release), 0);
	ATF_CHECK_EQ(pcie_kept_count(&kept), 2);
	pcie_bridge_windows_release(&a, fake_release);
	ATF_CHECK(!a.kept);
	ATF_CHECK_EQ(pcie_kept_count(&kept), 1);
	ATF_CHECK(!pcie_kept_overlaps_stoppable(&kept, WIN_A_MIN, 0x1000, NULL,
	    NULL));
	ATF_CHECK(pcie_kept_overlaps_stoppable(&kept, WIN_C_MIN, 0x1000, NULL,
	    NULL));
	/* Giving back again, or giving back what was never kept, does nothing. */
	pcie_bridge_windows_release(&a, fake_release);
	ATF_CHECK_EQ(pcie_kept_count(&kept), 1);
	pcie_bridge_windows_release(&b, fake_release);
	ATF_CHECK_EQ(pcie_kept_count(&kept), 0);
}

/* Two windows that round into one page are two entries, and both are kept. */
ATF_TC_WITHOUT_HEAD(windows_sharing_a_page_are_both_kept);
ATF_TC_BODY(windows_sharing_a_page_are_both_kept, tc)
{
	struct pcie_bridge_windows w = { .n = 0 };

	reset();
	ATF_REQUIRE(ADD(&w, WIN_A_MIN, WIN_A_MIN + 0x7ff));
	ATF_REQUIRE(ADD(&w, WIN_A_MIN + 0x900, WIN_A_MIN + 0xfff));
	ATF_CHECK_EQ(pcie_bridge_windows_keep(&w, fake_keep, fake_release), 0);
	ATF_CHECK_EQ(pcie_kept_count(&kept), 2);
	pcie_bridge_windows_release(&w, fake_release);
	ATF_CHECK_EQ(pcie_kept_count(&kept), 0);
}

/*
 * A bridge keeps its windows as the last step of its attach: the windows are
 * read first, and until the keep nothing is in the table, so an attach that
 * fails before it leaves nothing behind.
 */
ATF_TC_WITHOUT_HEAD(nothing_is_kept_until_the_keep);
ATF_TC_BODY(nothing_is_kept_until_the_keep, tc)
{
	struct pcie_bridge_windows w = { .n = 0 };

	reset();
	ATF_REQUIRE(ADD(&w, WIN_A_MIN, WIN_A_MAX));
	ATF_REQUIRE(ADD(&w, WIN_C_MIN, WIN_C_MAX));
	ATF_CHECK(!w.kept);
	ATF_CHECK_EQ(pcie_kept_count(&kept), 0);
	ATF_CHECK_EQ(keeps, 0);
	/* A bridge that goes before the keep gives back nothing, and no more. */
	pcie_bridge_windows_release(&w, fake_release);
	ATF_CHECK_EQ(pcie_kept_count(&kept), 0);
	ATF_CHECK_EQ(pcie_bridge_windows_keep(&w, fake_keep, fake_release), 0);
	ATF_CHECK_EQ(pcie_kept_count(&kept), 2);
}

/* A bridge with no memory window keeps nothing and says nothing. */
ATF_TC_WITHOUT_HEAD(a_bridge_with_no_window_keeps_nothing);
ATF_TC_BODY(a_bridge_with_no_window_keeps_nothing, tc)
{
	struct pcie_bridge_windows w = { .n = 0 };

	reset();
	ATF_CHECK_EQ(pcie_bridge_windows_keep(&w, fake_keep, fake_release), 0);
	ATF_CHECK(!w.kept);
	ATF_CHECK_EQ(keeps, 0);
	pcie_bridge_windows_release(&w, fake_release);
	ATF_CHECK_EQ(pcie_kept_count(&kept), 0);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, only_a_claimed_machine_and_an_as_asked_bridge_keeps);
	ATF_TP_ADD_TC(tp, a_window_is_made_whole_pages_outward);
	ATF_TP_ADD_TC(tp, a_window_is_kept_where_the_cpu_sees_it);
	ATF_TP_ADD_TC(tp, a_window_with_no_length_is_skipped);
	ATF_TP_ADD_TC(tp, windows_that_cannot_be_kept_are_refused);
	ATF_TP_ADD_TC(tp, a_ninth_window_finds_the_table_full);
	ATF_TP_ADD_TC(tp, kept_windows_are_left_alone_and_nothing_else);
	ATF_TP_ADD_TC(tp, a_refused_window_gives_back_the_others);
	ATF_TP_ADD_TC(tp, giving_back_one_bridge_leaves_the_others);
	ATF_TP_ADD_TC(tp, windows_sharing_a_page_are_both_kept);
	ATF_TP_ADD_TC(tp, nothing_is_kept_until_the_keep);
	ATF_TP_ADD_TC(tp, a_bridge_with_no_window_keeps_nothing);
	return (atf_no_error());
}
