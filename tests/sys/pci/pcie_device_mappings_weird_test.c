/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Adversarial tests of the policy of the Device mappings: every edge of a
 * RAM range byte for byte, the overlap against arithmetic with a carry, and
 * the policy against its table, with random RAM maps.  The seed is printed.
 */

#include <sys/param.h>

#include <stdint.h>

#include <atf-c.h>

#include "weird_common.h"
#include <dev/pci/pcie_device_mappings.h>

/* Every mapping of these tests can write, unless a test says it cannot. */
#define	ACC_RW	PCIE_ACCESS_READ_WRITE

/* Distinct stand-ins for VM_MEMATTR_UNCACHEABLE, _WRITE_COMBINING, _DEVICE. */
#define	UC	1
#define	WC	2
#define	WB	3
#define	DEV	4
#define	OTHER	5
#define	BULK	6

/* The number of random cases of each kind. */
#define	WEIRD_RANDOM_CASES	20000
#define	MAX_RAM_ENTRIES	8
#define	NEAR		3
#define	LONGEST		8
#define	ATTRS		5
#define	TOP_BITS	47

/*
 * Does [pa, pa + size) overlap [start, end)?  The end of the access is a sum
 * of 65 bits, kept as its low 64 bits and its carry, so that the arithmetic
 * does not depend on a type wider than 64 bits.
 */
static bool
ref_overlap(uint64_t pa, uint64_t size, uint64_t start, uint64_t end)
{
	uint64_t low = pa + size;
	bool carry = low < pa;

	if (size == 0 || start >= end)
		return (false);
	return (pa < end && (carry || low > start));
}

static bool
ref_in_ram(uint64_t pa, uint64_t size, const uint64_t *ram, u_int nram)
{
	u_int i;

	for (i = 0; i + 1 < nram; i += 2)
		if (ref_overlap(pa, size, ram[i], ram[i + 1]))
			return (true);
	return (false);
}

/* What the policy must make of a request: the rule of the manual. */
static int
ref_policy(int attr, bool in_ram, bool window_page)
{

	if (in_ram)
		return (attr);
	switch (attr) {
	case UC:
		return (BULK);
	case WC:
		return (BULK);
	case WB:
		return (window_page ? BULK : WB);
	default:
		return (attr);
	}
}

/* A random RAM map of sorted, separate ranges, any size and any place. */
static u_int
random_ram(uint64_t *ram)
{
	uint64_t at, len;
	u_int n, i;

	n = weird_below(MAX_RAM_ENTRIES / 2 + 1);
	at = weird_next() >> (64 - TOP_BITS);
	for (i = 0; i < n; i++) {
		len = (weird_next() >> (64 - TOP_BITS)) >>
		    weird_below(TOP_BITS);
		if (len == 0)
			len = 1;
		ram[2 * i] = at;
		ram[2 * i + 1] = at + len;
		at += len + 1 + (weird_next() >> (64 - TOP_BITS)) /
		    (1 + weird_below(TOP_BITS));
	}
	return (2 * n);
}

/* Every byte around the ends of every range, with every size. */
ATF_TC_WITHOUT_HEAD(weird_every_ram_edge_byte_for_byte);
ATF_TC_BODY(weird_every_ram_edge_byte_for_byte, tc)
{
	uint64_t ram[MAX_RAM_ENTRIES], pa, size;
	u_int nram, i, k, round;

	weird_seed(1);
	for (round = 0; round < 2000; round++) {
		nram = random_ram(ram);
		for (i = 0; i < nram; i++)
			for (k = 0; k < 2 * NEAR + 1; k++)
				for (size = 1; size <= LONGEST; size++) {
					pa = ram[i] + k - NEAR;
					ATF_REQUIRE_MSG(pcie_in_ram(pa,
					    size, ram, nram) == ref_in_ram(pa,
					    size, ram, nram), "pa %#jx size "
					    "%ju", (uintmax_t)pa,
					    (uintmax_t)size);
				}
	}
}

ATF_TC_WITHOUT_HEAD(weird_overlap_against_carry_arithmetic);
ATF_TC_BODY(weird_overlap_against_carry_arithmetic, tc)
{
	uint64_t pa, size, start, end;
	u_int i;

	weird_seed(2);
	for (i = 0; i < WEIRD_RANDOM_CASES; i++) {
		pa = weird_next() >> weird_below(64);
		size = weird_next() >> weird_below(64);
		start = weird_next() >> weird_below(64);
		end = weird_next() >> weird_below(64);
		ATF_REQUIRE_MSG(pcie_overlap(pa, size, start, end) ==
		    ref_overlap(pa, size, start, end), "pa %#jx size %#jx "
		    "[%#jx, %#jx)", (uintmax_t)pa, (uintmax_t)size,
		    (uintmax_t)start, (uintmax_t)end);
	}
}

ATF_TC_WITHOUT_HEAD(weird_an_empty_ram_range_overlaps_nothing);
ATF_TC_BODY(weird_an_empty_ram_range_overlaps_nothing, tc)
{
	static const uint64_t empty[] = { 0x1000, 0x1000, 0x9000, 0x8000 };
	uint64_t pa;

	/* An empty range, and one that ends before it starts, are not RAM. */
	for (pa = 0; pa < 0xa000; pa += 0x100)
		ATF_REQUIRE(!pcie_in_ram(pa, 0x100, empty, 4));
}

ATF_TC_WITHOUT_HEAD(weird_policy_against_the_table);
ATF_TC_BODY(weird_policy_against_the_table, tc)
{
	static const struct pcie_attrs attrs = {
		.uncacheable = UC, .write_combining = WC, .write_back = WB,
		.device = DEV, .device_bulk = BULK,
	};
	uint64_t ram[MAX_RAM_ENTRIES], pa, size;
	u_int nram, round, attr;
	bool in_ram, window_page;

	weird_seed(3);
	for (round = 0; round < WEIRD_RANDOM_CASES / 10; round++) {
		nram = random_ram(ram);
		pa = weird_next() >> (64 - TOP_BITS);
		size = 1 + weird_below(LONGEST);
		in_ram = ref_in_ram(pa, size, ram, nram);
		for (window_page = false; ; window_page = true) {
			for (attr = 1; attr <= ATTRS; attr++)
				ATF_REQUIRE_MSG(pcie_memattr_policy(
				    &attrs, attr, ACC_RW, pcie_in_ram(pa, size,
				    ram, nram), window_page) ==
				    ref_policy(attr, in_ram, window_page),
				    "attr %u pa %#jx page %d", attr,
				    (uintmax_t)pa, window_page);
			if (window_page)
				break;
		}
	}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_every_ram_edge_byte_for_byte);
	ATF_TP_ADD_TC(tp, weird_overlap_against_carry_arithmetic);
	ATF_TP_ADD_TC(tp, weird_an_empty_ram_range_overlaps_nothing);
	ATF_TP_ADD_TC(tp, weird_policy_against_the_table);
	return (atf_no_error());
}
