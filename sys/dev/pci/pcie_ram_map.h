/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The RAM map that the Device mappings of PCIe windows are decided against:
 * made searchable once, at boot, and asked at every mapping.  Pure, so that it
 * can be tested from userland.  See pcie_device_mappings(4).
 */

#ifndef	_DEV_PCI_PCIE_RAM_MAP_H_
#define	_DEV_PCI_PCIE_RAM_MAP_H_

#include <sys/types.h>
#ifdef	_KERNEL
#include <sys/libkern.h>
#else
#include <stdlib.h>
#endif

/* Does [pa, pa + size) overlap [start, end)?  Overflow-safe. */
static __inline bool
pcie_overlap(uint64_t pa, uint64_t size, uint64_t start, uint64_t end)
{

	if (size == 0 || start >= end)
		return (false);
	return (pa < end && (pa >= start || size > start - pa));
}

/* The words of one range of the RAM map: its start, then its end. */
#define	PCIE_RAM_RANGE_WORDS	2

/*
 * Does [pa, pa + size) overlap RAM?  "ram" is nram words, as physmem_all()
 * returns them: the start and the end of each range, so nram is twice the
 * number of ranges, and any number of ranges is looked at.
 */
static __inline bool
pcie_in_ram(uint64_t pa, uint64_t size, const uint64_t *ram, u_int nram)
{
	u_int i;

	for (i = 0; i + PCIE_RAM_RANGE_WORDS <= nram;
	    i += PCIE_RAM_RANGE_WORDS)
		if (pcie_overlap(pa, size, ram[i], ram[i + 1]))
			return (true);
	return (false);
}

/*
 * One range of the RAM map, as the decision holds it: [start, end).  The
 * kept map is sorted, its ranges are not empty and neither overlap nor
 * touch, so that a lookup is a binary search (pcie_ram_normalize()).
 */
struct pcie_ram_range {
	uint64_t	start;
	uint64_t	end;
};

/* Orders two ranges by their start; the comparison of qsort(). */
static __inline int
pcie_ram_cmp(const void *a, const void *b)
{
	const struct pcie_ram_range *x = a, *y = b;

	if (x->start != y->start)
		return (x->start < y->start ? -1 : 1);
	if (x->end != y->end)
		return (x->end < y->end ? -1 : 1);
	return (0);
}

/*
 * Make a RAM map searchable: drop the ranges with no room in them, sort the
 * rest by their start, and join those that overlap or touch.  Returns the
 * number of ranges that are left, which are the first ones of "r".  Whatever
 * order and overlap the firmware gave, an access overlaps the result exactly
 * where it overlaps one of the ranges that went in.  Done once, at boot.
 */
static __inline u_int
pcie_ram_normalize(struct pcie_ram_range *r, u_int n)
{
	u_int i, valid;

	for (i = valid = 0; i < n; i++)
		if (r[i].start < r[i].end)
			r[valid++] = r[i];
	if (valid > 1)
		qsort(r, valid, sizeof(r[0]), pcie_ram_cmp);
	for (i = n = 0; i < valid; i++) {
		if (n > 0 && r[i].start <= r[n - 1].end) {
			if (r[i].end > r[n - 1].end)
				r[n - 1].end = r[i].end;
		} else
			r[n++] = r[i];
	}
	return (n);
}

/*
 * Does [pa, pa + size) overlap RAM?  "r" is a map made by
 * pcie_ram_normalize(), n ranges.  The one range that can overlap is
 * the first that ends after pa: a binary search, O(log n), and the same
 * answer as pcie_in_ram() over the map that went in.
 */
static __inline bool
pcie_ram_overlaps(const struct pcie_ram_range *r, u_int n,
    uint64_t pa, uint64_t size)
{
	u_int low, high, mid;

	/* The first range with end > pa, or n when there is none. */
	for (low = 0, high = n; low < high; ) {
		mid = low + (high - low) / 2;
		if (r[mid].end > pa)
			high = mid;
		else
			low = mid + 1;
	}
	return (low < n && pcie_overlap(pa, size, r[low].start,
	    r[low].end));
}

#endif	/* _DEV_PCI_PCIE_RAM_MAP_H_ */
