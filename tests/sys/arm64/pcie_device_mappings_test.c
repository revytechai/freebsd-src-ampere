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

/* Distinct stand-ins for VM_MEMATTR_UNCACHEABLE, _WRITE_COMBINING, _DEVICE. */
#define	UC	1
#define	WC	2
#define	DEV	3
#define	OTHER	4

/* The page of a mapping; the sizes and the addresses are the tests' own. */
#define	PAGE		0x1000UL
/* RAM of the tests: two ranges, with a hole that is not RAM between them. */
static const uint64_t ram[] = {
	0x40000000UL, 0x80000000UL,
	0x200000000UL, 0x240000000UL
};
#define	NRAM		nitems(ram)
#define	HOLE_PA		0x100000000UL	/* between the two ranges of RAM */
#define	RAM_PA		0x50000000UL	/* in the first range */
#define	HIGH_RAM_PA	0x210000000UL	/* in the second range */

static int
policy(enum arm64_pcie_map_scope scope, uint64_t pa, int attr)
{

	return (arm64_pcie_memattr_policy(scope, attr,
	    arm64_pcie_in_ram(pa, PAGE, ram, NRAM), UC, WC, DEV));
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
	ATF_CHECK(!arm64_pcie_in_ram(0x240000000UL, PAGE, ram, NRAM));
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
 * The table of ampere_altra(4) section 4, a row each: outside RAM a kernel
 * mapping of an uncacheable or write-combining request is Device, a
 * program's mapping is never Device, and vmap_pfn() keeps the Device it
 * asked for.
 */
ATF_TC_WITHOUT_HEAD(policy_table);
ATF_TC_BODY(policy_table, tc)
{
	/* What is asked for, and what each scope makes of it outside RAM. */
	static const int asked[] = { UC, WC, DEV, OTHER };
	static const int kernel[] = { DEV, DEV, DEV, OTHER };
	static const int user[] = { UC, UC, UC, OTHER };
	static const int vmap[] = { UC, UC, DEV, OTHER };
	static const int *const want[] = { kernel, user, vmap };
	enum arm64_pcie_map_scope scope;
	size_t i;

	for (scope = ARM64_PCIE_MAP_KERNEL; scope <= ARM64_PCIE_MAP_VMAP;
	    scope++)
		for (i = 0; i < nitems(asked); i++) {
			ATF_CHECK_EQ_MSG(policy(scope, HOLE_PA, asked[i]),
			    want[scope][i], "scope %d asked %d", scope,
			    asked[i]);
			/* RAM is asked for what it is, in every scope. */
			ATF_CHECK_EQ(policy(scope, RAM_PA, asked[i]),
			    asked[i]);
			ATF_CHECK_EQ(policy(scope, HIGH_RAM_PA, asked[i]),
			    asked[i]);
		}
}

/* Asking again with the answer gives the answer: the policy is stable. */
ATF_TC_WITHOUT_HEAD(policy_is_stable);
ATF_TC_BODY(policy_is_stable, tc)
{
	static const int asked[] = { UC, WC, DEV, OTHER };
	static const uint64_t pas[] = { HOLE_PA, RAM_PA, HIGH_RAM_PA };
	enum arm64_pcie_map_scope scope;
	size_t i, j;
	int once;

	for (scope = ARM64_PCIE_MAP_KERNEL; scope <= ARM64_PCIE_MAP_VMAP;
	    scope++)
		for (i = 0; i < nitems(asked); i++)
			for (j = 0; j < nitems(pas); j++) {
				once = policy(scope, pas[j], asked[i]);
				ATF_CHECK_EQ(policy(scope, pas[j], once), once);
			}
}

/* The scopes are three, and a value that is not one changes nothing. */
ATF_TC_WITHOUT_HEAD(unknown_scope_changes_nothing);
ATF_TC_BODY(unknown_scope_changes_nothing, tc)
{
	enum arm64_pcie_map_scope bad;

	bad = (enum arm64_pcie_map_scope)99;
	ATF_CHECK_EQ(policy(bad, HOLE_PA, WC), WC);
	ATF_CHECK_EQ(policy(bad, HOLE_PA, DEV), DEV);
}

ATF_TC_WITHOUT_HEAD(resolve_auto_follows_detection);
ATF_TC_BODY(resolve_auto_follows_detection, tc)
{
	struct arm64_pcie_resolved r;

	r = arm64_pcie_device_mappings_resolve(true, ARM64_PCIE_ENABLE_AUTO);
	ATF_CHECK(r.active && !r.refused);
	r = arm64_pcie_device_mappings_resolve(false, ARM64_PCIE_ENABLE_AUTO);
	ATF_CHECK(!r.active && !r.refused);
}

/* Off is refused where the machine needs the mappings: they stay on. */
ATF_TC_WITHOUT_HEAD(resolve_off_is_refused_on_a_detected_machine);
ATF_TC_BODY(resolve_off_is_refused_on_a_detected_machine, tc)
{
	struct arm64_pcie_resolved r;

	r = arm64_pcie_device_mappings_resolve(true, ARM64_PCIE_ENABLE_OFF);
	ATF_CHECK(r.active);
	ATF_CHECK(r.refused);
	r = arm64_pcie_device_mappings_resolve(false, ARM64_PCIE_ENABLE_OFF);
	ATF_CHECK(!r.active);
	ATF_CHECK(!r.refused);
}

ATF_TC_WITHOUT_HEAD(resolve_on_elsewhere);
ATF_TC_BODY(resolve_on_elsewhere, tc)
{
	struct arm64_pcie_resolved r;

	r = arm64_pcie_device_mappings_resolve(false, ARM64_PCIE_ENABLE_ON);
	ATF_CHECK(r.active && !r.refused);
	r = arm64_pcie_device_mappings_resolve(true, ARM64_PCIE_ENABLE_ON);
	ATF_CHECK(r.active && !r.refused);
}

/* Any other value of the tunable is taken for auto, and is never refused. */
ATF_TC_WITHOUT_HEAD(resolve_other_values_are_auto);
ATF_TC_BODY(resolve_other_values_are_auto, tc)
{
	static const int other[] = { -2, 2, 7, INT32_MIN, INT32_MAX };
	struct arm64_pcie_resolved r;
	size_t i;

	for (i = 0; i < nitems(other); i++) {
		r = arm64_pcie_device_mappings_resolve(true, other[i]);
		ATF_CHECK(r.active && !r.refused);
		r = arm64_pcie_device_mappings_resolve(false, other[i]);
		ATF_CHECK(!r.active && !r.refused);
	}
}

/* The fixup is on exactly where the mappings are: one answer, not two. */
ATF_TC_WITHOUT_HEAD(fixup_follows_mappings);
ATF_TC_BODY(fixup_follows_mappings, tc)
{
	static const int enables[] = { ARM64_PCIE_ENABLE_AUTO,
	    ARM64_PCIE_ENABLE_OFF, ARM64_PCIE_ENABLE_ON };
	struct arm64_pcie_resolved r;
	size_t i;
	int detected;

	for (detected = 0; detected < 2; detected++)
		for (i = 0; i < nitems(enables); i++) {
			r = arm64_pcie_device_mappings_resolve(detected != 0,
			    enables[i]);
			ATF_CHECK_EQ(r.active, detected != 0 ||
			    enables[i] == ARM64_PCIE_ENABLE_ON);
		}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, range_boundaries);
	ATF_TP_ADD_TC(tp, no_ram_is_everything_a_window);
	ATF_TP_ADD_TC(tp, range_overflow);
	ATF_TP_ADD_TC(tp, policy_table);
	ATF_TP_ADD_TC(tp, policy_is_stable);
	ATF_TP_ADD_TC(tp, unknown_scope_changes_nothing);
	ATF_TP_ADD_TC(tp, resolve_auto_follows_detection);
	ATF_TP_ADD_TC(tp, resolve_off_is_refused_on_a_detected_machine);
	ATF_TP_ADD_TC(tp, resolve_on_elsewhere);
	ATF_TP_ADD_TC(tp, resolve_other_values_are_auto);
	ATF_TP_ADD_TC(tp, fixup_follows_mappings);
	return (atf_no_error());
}
