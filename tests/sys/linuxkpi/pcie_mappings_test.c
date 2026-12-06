/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the memory attribute policy of the forced device mappings,
 * used by LinuxKPI on arm64 (linux/pcie_mappings.h).
 */

#include <sys/param.h>

#include <stdint.h>

#include <linux/pcie_mappings.h>
#include <sys/platform_quirks.h>

#include <atf-c.h>

#include "fixtures.h"
#include "fixtures/fixture_memory.h"

/* Distinct stand-ins for VM_MEMATTR_UNCACHEABLE, _WRITE_COMBINING, _DEVICE. */
#define	UC	1
#define	WC	2
#define	DEV	3
#define	OTHER	4

#define	PCIE_PA		0x200000000000UL	/* first device window */
#define	OTHER_PA	0x100000000000UL	/* outside every window */

/* The device windows of the row of the made-up platform of the registry. */
static const struct platform_window fixture_windows[] = {
	{ 0, FIXTURE_WINDOW_LOW_END },
	{ FIXTURE_WINDOW_HIGH0_START, FIXTURE_WINDOW_HIGH0_END },
	{ FIXTURE_WINDOW_HIGH1_START, FIXTURE_WINDOW_HIGH1_END },
};
#define	NFIXTURE_WINDOWS	nitems(fixture_windows)

static const struct lkpi_pcie_mappings_attrs at = {
	.uc = UC, .wc = WC, .dev = DEV,
	.windows = fixture_windows, .nwindows = NFIXTURE_WINDOWS
};

static int
fixture_range(uint64_t pa, uint64_t size, const uint64_t *r, u_int nr)
{

	return (lkpi_pcie_mappings_range(pa, size, r, nr, fixture_windows,
	    NFIXTURE_WINDOWS));
}

/* A RAM map: 1-2 GiB is RAM, the rest of the low 2 GiB is not. */
static const uint64_t ram[] = { 0x40000000UL, 0x80000000UL };
#define	NRAM		nitems(ram)
#define	LOW_PCIE_PA	0x10000000UL	/* below 2 GiB, not RAM */
#define	LOW_RAM_PA	0x50000000UL	/* below 2 GiB, RAM */

static int
attr(int mode, int scope, uint64_t pa, int a)
{

	return (lkpi_pcie_mappings_memattr(mode, scope, pa, 0x1000, a, &at, ram,
	    NRAM));
}

ATF_TC_WITHOUT_HEAD(range_boundaries);
ATF_TC_BODY(range_boundaries, tc)
{
	/* Low window: below 2 GiB, minus RAM. */
	ATF_CHECK(fixture_range(0, 0x1000, ram, NRAM));
	ATF_CHECK(fixture_range(0x3ffff000UL, 0x1000, ram, NRAM));
	ATF_CHECK(!fixture_range(0x7ffff000UL, 0x1000, ram, NRAM));
	ATF_CHECK(!fixture_range(0x80000000UL, 0x1000, ram, NRAM));
	ATF_CHECK(fixture_range(0x7ffff000UL, 0x1000, NULL, 0));
	/* High window 0: [0x2000_0000_0000, 0x4000_0000_0000). */
	ATF_CHECK(!fixture_range(0x1ffffffff000UL, 0x1000, ram,
	    NRAM));
	ATF_CHECK(fixture_range(0x1ffffffff000UL, 0x2000, ram,
	    NRAM));
	ATF_CHECK(fixture_range(0x200000000000UL, 0x1000, ram,
	    NRAM));
	ATF_CHECK(fixture_range(0x3ffffffff000UL, 0x1000, ram,
	    NRAM));
	ATF_CHECK(!fixture_range(0x400000000000UL, 0x1000, ram,
	    NRAM));
	/* High window 1: [0x6000_0000_0000, 0x8000_0000_0000). */
	ATF_CHECK(!fixture_range(0x5ffffffff000UL, 0x1000, ram,
	    NRAM));
	ATF_CHECK(fixture_range(0x600000000000UL, 0x1000, ram,
	    NRAM));
	ATF_CHECK(fixture_range(0x7ffffffff000UL, 0x1000, ram,
	    NRAM));
	ATF_CHECK(!fixture_range(0x800000000000UL, 0x1000, ram,
	    NRAM));
	/* Between the windows. */
	ATF_CHECK(!fixture_range(OTHER_PA, 0x1000, ram, NRAM));
}

/* A low address that is RAM is not a device window, kernel or user path. */
ATF_TC_WITHOUT_HEAD(low_ram_not_window);
ATF_TC_BODY(low_ram_not_window, tc)
{
	int mode;

	ATF_CHECK(lkpi_pcie_mappings_in_ram(LOW_RAM_PA, 0x1000, ram, NRAM));
	ATF_CHECK(!lkpi_pcie_mappings_in_ram(LOW_PCIE_PA, 0x1000, ram, NRAM));
	/* A range that only touches RAM is RAM. */
	ATF_CHECK(lkpi_pcie_mappings_in_ram(0x3ffff000UL, 0x2000, ram, NRAM));
	for (mode = LKMAP_MODE_KERNEL; mode <= LKMAP_MODE_KERNEL; mode++) {
		ATF_CHECK_EQ(attr(mode, LKMAP_SCOPE_KERNEL, LOW_RAM_PA, UC),
		    UC);
		ATF_CHECK_EQ(attr(mode, LKMAP_SCOPE_KERNEL, LOW_RAM_PA, WC),
		    WC);
		ATF_CHECK_EQ(attr(mode, LKMAP_SCOPE_KERNEL, LOW_PCIE_PA, UC),
		    DEV);
	}
	/* The policy off: every attribute is left as it was asked for. */
	ATF_CHECK_EQ(attr(LKMAP_MODE_OFF, LKMAP_SCOPE_KERNEL, LOW_RAM_PA, UC),
	    UC);
	ATF_CHECK_EQ(attr(LKMAP_MODE_OFF, LKMAP_SCOPE_KERNEL, LOW_PCIE_PA, UC),
	    UC);
}

/* RAM is excluded from the high windows as well. */
ATF_TC_WITHOUT_HEAD(high_ram_not_window);
ATF_TC_BODY(high_ram_not_window, tc)
{
	/* RAM above 32 TiB, inside the first high window. */
	static const uint64_t hram[] = { 0x200000000000UL, 0x200040000000UL };

	ATF_CHECK(!fixture_range(0x200000001000UL, 0x1000, hram, 2));
	ATF_CHECK(fixture_range(0x200040000000UL, 0x1000, hram, 2));
	/* A range that only partly overlaps RAM is not converted either. */
	ATF_CHECK(!fixture_range(0x1fffffffff00UL, 0x200, hram, 2));
	ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(LKMAP_MODE_KERNEL,
	    LKMAP_SCOPE_KERNEL, 0x200000001000UL, 0x1000, UC, &at, hram, 2),
	    UC);
	ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(LKMAP_MODE_KERNEL,
	    LKMAP_SCOPE_KERNEL, 0x200040000000UL, 0x1000, UC, &at, hram, 2),
	    DEV);
}

ATF_TC_WITHOUT_HEAD(mode_off);
ATF_TC_BODY(mode_off, tc)
{
	/* Off is stock everywhere, whatever the request and address. */
	ATF_CHECK_EQ(attr(LKMAP_MODE_OFF, LKMAP_SCOPE_KERNEL, PCIE_PA, UC), UC);
	ATF_CHECK_EQ(attr(LKMAP_MODE_OFF, LKMAP_SCOPE_KERNEL, PCIE_PA, WC), WC);
	ATF_CHECK_EQ(attr(LKMAP_MODE_OFF, LKMAP_SCOPE_KERNEL, OTHER_PA, WC),
	    WC);
	ATF_CHECK_EQ(attr(LKMAP_MODE_OFF, LKMAP_SCOPE_USER, LOW_PCIE_PA, WC),
	    WC);
}

ATF_TC_WITHOUT_HEAD(mode_kernel);
ATF_TC_BODY(mode_kernel, tc)
{
	/* The policy applies to the kernel's own mappings. */
	ATF_CHECK_EQ(attr(LKMAP_MODE_KERNEL, LKMAP_SCOPE_KERNEL, PCIE_PA, WC),
	    DEV);
	ATF_CHECK_EQ(attr(LKMAP_MODE_KERNEL, LKMAP_SCOPE_KERNEL, PCIE_PA, UC),
	    DEV);
	ATF_CHECK_EQ(attr(LKMAP_MODE_KERNEL, LKMAP_SCOPE_KERNEL, OTHER_PA, WC),
	    WC);
}

/*
 * The three scopes.
 *
 *  - a kernel mapping of a device window is Device;
 *  - a program's mapping is never Device: an unaligned access to Device
 *    memory is a SIGBUS that the kernel cannot emulate, so a Device
 *    request is uncacheable there;
 *  - the pages of vmap_pfn() keep the Device they asked for: they are the
 *    kernel's pages, mapped for a program, and the erratum is not worked
 *    around for them.
 */
struct scope_case {
	int	scope;
	uint64_t pa;
	int	attr;
	int	expected;
	const char *what;
};

static const struct scope_case scope_cases[] = {
	{ LKMAP_SCOPE_KERNEL, PCIE_PA, WC, DEV,
	    "a kernel mapping of a window" },
	{ LKMAP_SCOPE_KERNEL, PCIE_PA, UC, DEV,
	    "a kernel mapping of a window" },
	{ LKMAP_SCOPE_KERNEL, OTHER_PA, WC, WC,
	    "a kernel mapping outside the windows" },
	{ LKMAP_SCOPE_KERNEL, LOW_RAM_PA, WC, WC, "a kernel mapping of RAM" },
	{ LKMAP_SCOPE_USER, PCIE_PA, WC, UC,
	    "a program's mapping of a window" },
	{ LKMAP_SCOPE_USER, PCIE_PA, UC, UC,
	    "a program's mapping of a window" },
	{ LKMAP_SCOPE_USER, PCIE_PA, DEV, UC,
	    "a program's mapping of a window" },
	{ LKMAP_SCOPE_USER, OTHER_PA, WC, WC,
	    "a program's mapping outside the windows" },
	{ LKMAP_SCOPE_USER, OTHER_PA, DEV, DEV,
	    "a program's mapping outside the windows" },
	{ LKMAP_SCOPE_VMAP, PCIE_PA, WC, UC, "the pages of vmap_pfn()" },
	{ LKMAP_SCOPE_VMAP, PCIE_PA, UC, UC, "the pages of vmap_pfn()" },
	{ LKMAP_SCOPE_VMAP, PCIE_PA, DEV, DEV, "the pages of vmap_pfn()" },
};

ATF_TC_WITHOUT_HEAD(the_scopes);
ATF_TC_BODY(the_scopes, tc)
{
	u_int i;

	for (i = 0; i < nitems(scope_cases); i++)
		ATF_CHECK_MSG(attr(LKMAP_MODE_KERNEL, scope_cases[i].scope,
		    scope_cases[i].pa, scope_cases[i].attr) ==
		    scope_cases[i].expected, "%s: attribute %d",
		    scope_cases[i].what, scope_cases[i].attr);
	/* The policy off: every attribute is left as it was asked for. */
	for (i = 0; i < nitems(scope_cases); i++)
		ATF_CHECK_MSG(attr(LKMAP_MODE_OFF, scope_cases[i].scope,
		    scope_cases[i].pa, scope_cases[i].attr) ==
		    scope_cases[i].attr,
		    "%s: the policy off", scope_cases[i].what);
}

/*
 * Every mode of the policy has a producer: the state in effect is the
 * only thing that makes one.  A mode that nothing produces is a mode that
 * cannot be reached, and its behaviour is a promise nobody keeps.
 */
ATF_TC_WITHOUT_HEAD(every_mode_has_a_producer);
ATF_TC_BODY(every_mode_has_a_producer, tc)
{
	int mode;

	/* The two modes of the enum, and the two the state can have. */
	ATF_CHECK_EQ(lkpi_pcie_mappings_mode(0), LKMAP_MODE_OFF);
	ATF_CHECK_EQ(lkpi_pcie_mappings_mode(1), LKMAP_MODE_KERNEL);
	ATF_CHECK_EQ(LKMAP_MODE_OFF, 0);
	ATF_CHECK_EQ(LKMAP_MODE_KERNEL, 1);
	/* There is no third mode: a program never gets Device. */
	for (mode = LKMAP_MODE_KERNEL; mode <= LKMAP_MODE_KERNEL; mode++)
		ATF_CHECK(attr(mode, LKMAP_SCOPE_USER, PCIE_PA, UC) != DEV);
}

/*
 * io_mapping_init_wc() records lkpi_pcie_mappings_ioremap_wc_attr(); the
 * mapping is made with exactly that attribute, and the policy leaves it as
 * it is.  It must be the attribute ioremap_wc() asks _ioremap_attr() for,
 * after the policy.
 */
ATF_TC_WITHOUT_HEAD(io_mapping_attr);
ATF_TC_BODY(io_mapping_attr, tc)
{
	uint64_t pa[] = { 0, LOW_PCIE_PA, LOW_RAM_PA, PCIE_PA, OTHER_PA };
	int mode, rec, asked;
	u_int i;

	for (mode = LKMAP_MODE_OFF; mode <= LKMAP_MODE_KERNEL; mode++)
		for (i = 0; i < nitems(pa); i++) {
			rec = lkpi_pcie_mappings_ioremap_wc_attr(mode, pa[i],
			    0x1000, &at, ram, NRAM);
			asked = lkpi_pcie_mappings_memattr(mode,
			    LKMAP_SCOPE_KERNEL, pa[i], 0x1000,
			    lkpi_pcie_mappings_wc_attr(mode, WC, UC), &at, ram,
			    NRAM);
			ATF_CHECK_EQ(rec, asked);
			/* Mapping with the record changes nothing. */
			ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(mode,
			    LKMAP_SCOPE_KERNEL, pa[i], 0x1000, rec, &at, ram,
			    NRAM), rec);
		}
	/* The case that was wrong: the window of such a platform is Device. */
	ATF_CHECK_EQ(lkpi_pcie_mappings_ioremap_wc_attr(LKMAP_MODE_KERNEL,
	    PCIE_PA, 0x1000, &at, ram, NRAM), DEV);
	/* Not forced (mode off): stock write-combining. */
	ATF_CHECK_EQ(lkpi_pcie_mappings_ioremap_wc_attr(LKMAP_MODE_OFF, PCIE_PA,
	    0x1000, &at, ram, NRAM), WC);
}

ATF_TC_WITHOUT_HEAD(other_attrs_untouched);
ATF_TC_BODY(other_attrs_untouched, tc)
{
	ATF_CHECK_EQ(attr(LKMAP_MODE_KERNEL, LKMAP_SCOPE_KERNEL, PCIE_PA,
	    OTHER), OTHER);
	ATF_CHECK_EQ(attr(LKMAP_MODE_KERNEL, LKMAP_SCOPE_KERNEL, PCIE_PA, DEV),
	    DEV);
}

ATF_TC_WITHOUT_HEAD(not_forced_is_stock);
ATF_TC_BODY(not_forced_is_stock, tc)
{
	int a;
	uint64_t pa[] = { 0, PCIE_PA, OTHER_PA, 0x7ffffffff000UL, LOW_PCIE_PA };
	int scope;
	u_int i;

	/* The policy off: every input returns the requested attr. */
	for (a = 0; a <= OTHER; a++)
		for (scope = LKMAP_SCOPE_KERNEL; scope <= LKMAP_SCOPE_USER;
		    scope++)
			for (i = 0; i < nitems(pa); i++)
				ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(
				    LKMAP_MODE_OFF, scope, pa[i], 0x1000, a,
				    &at, ram, NRAM), a);
	ATF_CHECK_EQ(lkpi_pcie_mappings_wc_attr(LKMAP_MODE_OFF, WC, UC), WC);
	ATF_CHECK_EQ(lkpi_pcie_mappings_wc_attr(LKMAP_MODE_KERNEL, WC, UC), UC);
}

/*
 * The knob: every (setting, quirk) pair.  This is the function the
 * kernel call sites use, so a knob that opens where the platform needs
 * the forced mappings fails here.
 */
ATF_TC_WITHOUT_HEAD(knob_pairs);
ATF_TC_BODY(knob_pairs, tc)
{
	/* Automatic follows the platform. */
	ATF_CHECK_EQ(platform_pcie_mappings_active_in(PQ_VALUE_AUTO,
	    PQ_QUIRK_NONE), 0);
	ATF_CHECK_EQ(platform_pcie_mappings_active_in(PQ_VALUE_AUTO,
	    PQ_PCIE_DEVICE_MAPPINGS), 1);
	/* Off is refused where the platform needs the quirk. */
	ATF_CHECK_EQ(platform_pcie_mappings_active_in(PQ_VALUE_OFF,
	    PQ_QUIRK_NONE), 0);
	ATF_CHECK_EQ(platform_pcie_mappings_active_in(PQ_VALUE_OFF,
	    PQ_PCIE_DEVICE_MAPPINGS), 1);
	ATF_CHECK_EQ(platform_knob_off_refused(PQ_VALUE_OFF,
	    PQ_PCIE_DEVICE_MAPPINGS, PQ_PCIE_DEVICE_MAPPINGS), 1);
	ATF_CHECK_EQ(platform_knob_off_refused(PQ_VALUE_OFF, PQ_QUIRK_NONE,
	    PQ_PCIE_DEVICE_MAPPINGS), 0);
	/* On: the operator asks for the mappings, quirk or not. */
	ATF_CHECK_EQ(platform_pcie_mappings_active_in(PQ_VALUE_ON,
	    PQ_QUIRK_NONE), 1);
	/* The effective LinuxKPI mode, from the state in effect. */
	ATF_CHECK_EQ(lkpi_pcie_mappings_mode(0), LKMAP_MODE_OFF);
	ATF_CHECK_EQ(lkpi_pcie_mappings_mode(1), LKMAP_MODE_KERNEL);

	/* Not forced, automatic: the whole policy is stock. */
	ATF_CHECK_EQ(attr(lkpi_pcie_mappings_mode(
	    platform_pcie_mappings_active_in(PQ_VALUE_AUTO, PQ_QUIRK_NONE)),
	    LKMAP_SCOPE_KERNEL, PCIE_PA, WC), WC);
	ATF_CHECK_EQ(attr(lkpi_pcie_mappings_mode(
	    platform_pcie_mappings_active_in(PQ_VALUE_AUTO, PQ_QUIRK_NONE)),
	    LKMAP_SCOPE_USER, PCIE_PA, UC), UC);
}

ATF_TC_WITHOUT_HEAD(range_overflow);
ATF_TC_BODY(range_overflow, tc)
{
	/* pa + size wraps: must not be mistaken for a small range. */
	ATF_CHECK(fixture_range(0x5ffffffff000UL, UINT64_MAX, ram,
	    NRAM));
	ATF_CHECK(fixture_range(0x400000000000UL, UINT64_MAX, ram,
	    NRAM));
	ATF_CHECK(!fixture_range(0x800000000000UL, UINT64_MAX, ram,
	    NRAM));
	ATF_CHECK(!fixture_range(UINT64_MAX, 0x1000, ram, NRAM));
	ATF_CHECK(!fixture_range(UINT64_MAX - 0xfff, 0x2000, ram,
	    NRAM));
	/* An empty range overlaps nothing. */
	ATF_CHECK(!lkpi_pcie_mappings_overlap(0x10, 0, 0x10, 0x20));
	ATF_CHECK(!fixture_range(PCIE_PA, 0, ram, NRAM));
	ATF_CHECK(lkpi_pcie_mappings_overlap(0x10, 1, 0x10, 0x20));
	ATF_CHECK(!lkpi_pcie_mappings_overlap(0x20, 0x10, 0x10, 0x20));
	ATF_CHECK(lkpi_pcie_mappings_overlap(0x8, 0x10, 0x10, 0x20));
}

/*
 * The device windows are the ones the registry knows: below 2 GiB and the
 * two high windows.  A bar outside them is not forced, whatever the
 * operator asks for: the forced mappings are for the device windows of
 * the platform, and a platform whose windows are elsewhere needs its own
 * row of the registry.
 */
ATF_TC_WITHOUT_HEAD(a_bar_outside_the_windows_is_not_forced);
ATF_TC_BODY(a_bar_outside_the_windows_is_not_forced, tc)
{
	ATF_CHECK_EQ(lkpi_pcie_mappings_ioremap_wc_attr(LKMAP_MODE_KERNEL,
	    OTHER_PA, 0x1000, &at, ram, NRAM), UC);
	ATF_CHECK_EQ(fixture_range(OTHER_PA, 0x1000, ram, NRAM), 0);
	/* The windows themselves are the ones the registry names. */
	ATF_CHECK_EQ(FIXTURE_WINDOW_LOW_END, 0x80000000UL);
	ATF_CHECK_EQ(FIXTURE_WINDOW_HIGH0_START, 0x200000000000UL);
	ATF_CHECK_EQ(FIXTURE_WINDOW_HIGH0_END, 0x400000000000UL);
	ATF_CHECK_EQ(FIXTURE_WINDOW_HIGH1_START, 0x600000000000UL);
	ATF_CHECK_EQ(FIXTURE_WINDOW_HIGH1_END, 0x800000000000UL);
}

/* The forced mappings are in effect. */
static int
get_forced(void)
{

	return (1);
}

/*
 * A user mapping is never Device while the forced mappings are in effect,
 * even when it is asked for the attribute an io_mapping recorded for its
 * kernel mapping (io_mapping_map_user()).  vmap_pfn() is not a user
 * mapping and keeps the Device it asks for.
 */
ATF_TC_WITHOUT_HEAD(user_mapping_never_device);
ATF_TC_BODY(user_mapping_never_device, tc)
{
	uint64_t pa[] = { 0x1000, PCIE_PA, PCIE_PA + 0x10000000UL,
	    0x600000000000UL };
	int a, kattr, u;
	u_int i;

	for (i = 0; i < nitems(pa); i++) {
		/* The kernel mapping is Device, and records Device. */
		kattr = lkpi_pcie_mappings_ioremap_wc_attr(LKMAP_MODE_KERNEL,
		    pa[i], 0x1000, &at, ram, NRAM);
		ATF_CHECK_EQ(kattr, DEV);
		/* The user mapping is asked for the same: not Device. */
		u = lkpi_pcie_mappings_user_memattr(LKMAP_MODE_KERNEL, pa[i],
		    0x1000, kattr, &at, ram, NRAM);
		ATF_CHECK_EQ(u, UC);
		/* Asking again with the answer gives the same answer. */
		ATF_CHECK_EQ(lkpi_pcie_mappings_user_memattr(LKMAP_MODE_KERNEL,
		    pa[i], 0x1000, u, &at, ram, NRAM), u);
		/* Write-combining and uncacheable: not Device either. */
		ATF_CHECK_EQ(lkpi_pcie_mappings_user_memattr(LKMAP_MODE_KERNEL,
		    pa[i], 0x1000, WC, &at, ram, NRAM), UC);
		ATF_CHECK_EQ(lkpi_pcie_mappings_user_memattr(LKMAP_MODE_KERNEL,
		    pa[i], 0x1000, UC, &at, ram, NRAM), UC);
		/* Any other attribute is left as it was asked for. */
		ATF_CHECK_EQ(lkpi_pcie_mappings_user_memattr(LKMAP_MODE_KERNEL,
		    pa[i], 0x1000, OTHER, &at, ram, NRAM), OTHER);
		/* The policy off: every attribute is left as asked for. */
		for (a = UC; a <= DEV; a++)
			ATF_CHECK_EQ(lkpi_pcie_mappings_user_memattr(
			    LKMAP_MODE_OFF, pa[i], 0x1000, a, &at, ram, NRAM),
			    a);
		/* vmap_pfn(): the scope of the pages of a program: Device. */
		ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(LKMAP_MODE_KERNEL,
		    LKMAP_SCOPE_VMAP, pa[i], 0x1000, DEV, &at, ram, NRAM), DEV);
	}
	/* Not in a window, not RAM: the attribute is left alone. */
	ATF_CHECK_EQ(lkpi_pcie_mappings_user_memattr(LKMAP_MODE_KERNEL,
	    0x40000000UL, 0x1000, DEV, &at, ram, NRAM), DEV);
	ATF_CHECK_EQ(lkpi_pcie_mappings_user_memattr(LKMAP_MODE_KERNEL,
	    0x200000000UL, 0x1000, DEV, &at, ram, NRAM), DEV);
	/* The kernel mapping keeps Device. */
	ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(LKMAP_MODE_KERNEL,
	    LKMAP_SCOPE_KERNEL, PCIE_PA, 0x1000, DEV, &at, ram, NRAM), DEV);
	/* The state is read through the one getter. */
	ATF_CHECK_EQ(lkpi_pcie_mappings_user_memattr_get(get_forced, PCIE_PA,
	    0x1000, DEV, &at, ram, NRAM), UC);
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, not_forced_is_stock);
	ATF_TP_ADD_TC(tp, knob_pairs);
	ATF_TP_ADD_TC(tp, low_ram_not_window);
	ATF_TP_ADD_TC(tp, high_ram_not_window);
	ATF_TP_ADD_TC(tp, io_mapping_attr);
	ATF_TP_ADD_TC(tp, range_overflow);
	ATF_TP_ADD_TC(tp, range_boundaries);
	ATF_TP_ADD_TC(tp, mode_off);
	ATF_TP_ADD_TC(tp, mode_kernel);
	ATF_TP_ADD_TC(tp, the_scopes);
	ATF_TP_ADD_TC(tp, every_mode_has_a_producer);
	ATF_TP_ADD_TC(tp, other_attrs_untouched);
	ATF_TP_ADD_TC(tp, user_mapping_never_device);
	ATF_TP_ADD_TC(tp, a_bar_outside_the_windows_is_not_forced);
	return (atf_no_error());
}
