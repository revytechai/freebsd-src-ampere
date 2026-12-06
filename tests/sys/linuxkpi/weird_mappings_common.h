/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the weird tests of the forced device mappings share: the random
 * generator, the device windows and the RAM of the tests, and the references
 * that the policy is held to.
 */

#ifndef	_WEIRD_MAPPINGS_COMMON_H_
#define	_WEIRD_MAPPINGS_COMMON_H_

#include <sys/mman.h>

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <linux/pcie_mappings.h>
#include <sys/platform_quirks.h>

#include <atf-c.h>

#include "fixtures.h"
#include "weird_common.h"

/* The random generator is the one of the other weird tests. */
#define	rng_seed(salt)	weird_seed(salt)
#define	rng64()		weird_next()
#define	rng32()		weird_u32()
#define	below(n)	weird_below(n)
#define	seed_used	weird_seed_used
#include "fixtures/fixture_memory.h"

#define	MAPPINGS_RANDOM_CASES	200000
#define	MAX_RAM_ENTRIES		6
#define	NEAR			3
/* The device windows of the platforms the registry knows. */
#define	LOW_WINDOW_END		0x80000000ULL
#define	HIGH0_WINDOW_START	0x200000000000ULL
#define	HIGH0_WINDOW_END	0x400000000000ULL
#define	HIGH1_WINDOW_START	0x600000000000ULL
#define	HIGH1_WINDOW_END	0x800000000000ULL

/* Distinct stand-ins for VM_MEMATTR_UNCACHEABLE, _WRITE_COMBINING, _DEVICE. */
#define	UC	1
#define	WC	2
#define	DEV	3
#define	OTHER	4

/* The windows of the registry, as the reference has them. */
static const struct platform_window windows[] = {
	{ 0, FIXTURE_WINDOW_LOW_END },
	{ FIXTURE_WINDOW_HIGH0_START, FIXTURE_WINDOW_HIGH0_END },
	{ FIXTURE_WINDOW_HIGH1_START, FIXTURE_WINDOW_HIGH1_END },
};

static const struct lkpi_pcie_mappings_attrs at = {
	.uc = UC, .wc = WC, .dev = DEV,
	.windows = windows, .nwindows = nitems(windows)
};

static __inline int
fixture_range(uint64_t pa, uint64_t size, const uint64_t *r, u_int nr)
{

	return (lkpi_pcie_mappings_range(pa, size, r, nr, windows,
	    nitems(windows)));
}

/* Does [pa, pa + size) overlap [start, end)?  Arithmetic of 128 bits. */
static __inline int
ref_overlap(uint64_t pa, uint64_t size, uint64_t start, uint64_t end)
{

	if (size == 0 || start >= end)
		return (0);
	return (pa < end && (__uint128_t)pa + size > start);
}

static __inline int
ref_in_ram(uint64_t pa, uint64_t size, const uint64_t *ram, u_int nram)
{
	u_int i;

	for (i = 0; i + 1 < nram; i += 2)
		if (ref_overlap(pa, size, ram[i], ram[i + 1]))
			return (1);
	return (0);
}

static __inline int
ref_in_window(uint64_t pa, uint64_t size, const uint64_t *ram, u_int nram)
{
	u_int i;

	if (ref_in_ram(pa, size, ram, nram))
		return (0);
	for (i = 0; i < nitems(windows); i++)
		if (ref_overlap(pa, size, windows[i].start, windows[i].end))
			return (1);
	return (0);
}

/* What the policy must make of a request: the table of the header. */
static __inline int
ref_attr(int mode, int scope, uint64_t pa, uint64_t size, int attr,
    const uint64_t *ram, u_int nram)
{
	int in_window;

	if (mode == LKMAP_MODE_OFF)
		return (attr);
	in_window = ref_in_window(pa, size, ram, nram);
	if (!in_window)
		return (attr);
	switch (scope) {
	case LKMAP_SCOPE_KERNEL:
		return (attr == UC || attr == WC ? DEV : attr);
	case LKMAP_SCOPE_USER:
		return (attr == UC || attr == WC || attr == DEV ? UC : attr);
	default:
		/* The pages of vmap_pfn(): Device is kept, WC is UC. */
		if (attr == WC)
			return (UC);
		return (attr);
	}
}

/* The addresses worth trying around the edge of a range. */
static __inline uint64_t
around(uint64_t edge, unsigned int k)
{

	return (edge + k - NEAR);
}

#endif	/* _WEIRD_MAPPINGS_COMMON_H_ */
