/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The ranges that a driver keeps: physical ranges that are not RAM, that a
 * driver owns and wants mapped as it asks, which the rule of the Device
 * mappings of PCIe windows leaves alone as it leaves RAM.  Pure, so that it
 * can be tested from userland.  See pcie_device_mappings(4).
 *
 * The table has a fixed room.  Each registration is an entry of its own:
 * entries may overlap, the range that is kept is their union, and a release
 * removes one entry with exactly the bounds of the registration.  A reader
 * takes no lock: the table is a sequence lock, so a reader that overlaps a
 * change reads again.  The writers are serialised by the caller.
 */

#ifndef	_ARM64_PCIE_KEPT_RANGES_H_
#define	_ARM64_PCIE_KEPT_RANGES_H_

#include <sys/types.h>
#include <sys/errno.h>

/* The number of ranges that can be kept at once, over all drivers. */
#define	ARM64_PCIE_KEPT_RANGES_MAX	64

/* What a change of the table comes to. */
enum arm64_pcie_kept_result {
	ARM64_PCIE_KEPT_OK = 0,		/* done */
	ARM64_PCIE_KEPT_INVALID,	/* an empty range, or one that wraps */
	ARM64_PCIE_KEPT_FULL,		/* the room for ranges is used up */
	ARM64_PCIE_KEPT_NOT_FOUND	/* no registration has these bounds */
};

/* One entry: [start, end); an entry with no room in it is a free slot. */
struct arm64_pcie_kept_range {
	uint64_t	start;
	uint64_t	end;
};

/* The sequence number is odd while a writer is changing the table. */
#define	ARM64_PCIE_KEPT_WRITING		1U

struct arm64_pcie_kept {
	uint32_t			seq;
	struct arm64_pcie_kept_range	range[ARM64_PCIE_KEPT_RANGES_MAX];
};

/* The error number of a result, as the kernel gives it back to a driver. */
static __inline int
arm64_pcie_kept_errno(enum arm64_pcie_kept_result result)
{

	switch (result) {
	case ARM64_PCIE_KEPT_OK:
		return (0);
	case ARM64_PCIE_KEPT_INVALID:
		return (EINVAL);
	case ARM64_PCIE_KEPT_FULL:
		return (ENOSPC);
	case ARM64_PCIE_KEPT_NOT_FOUND:
		return (ENOENT);
	}
	return (EINVAL);
}

/* Does [pa, pa + size) overlap [start, end)?  Overflow-safe. */
static __inline bool
arm64_pcie_kept_hit(uint64_t pa, uint64_t size, uint64_t start, uint64_t end)
{

	if (size == 0 || start >= end)
		return (false);
	return (pa < end && (pa >= start || size > start - pa));
}

/*
 * Does [pa, pa + size) overlap a range that is kept?  Takes no lock, and may
 * be called from any context: a pass that a writer overlapped is made again.
 */
static __inline bool
arm64_pcie_kept_overlaps(const struct arm64_pcie_kept *k, uint64_t pa,
    uint64_t size)
{
	uint32_t before;
	bool hit;
	u_int i;

	do {
		before = __atomic_load_n(&k->seq, __ATOMIC_ACQUIRE);
		hit = false;
		for (i = 0; i < ARM64_PCIE_KEPT_RANGES_MAX && !hit; i++)
			hit = arm64_pcie_kept_hit(pa, size,
			    __atomic_load_n(&k->range[i].start,
			    __ATOMIC_RELAXED),
			    __atomic_load_n(&k->range[i].end,
			    __ATOMIC_RELAXED));
		__atomic_thread_fence(__ATOMIC_ACQUIRE);
	} while ((before & ARM64_PCIE_KEPT_WRITING) != 0 ||
	    before != __atomic_load_n(&k->seq, __ATOMIC_RELAXED));
	return (hit);
}

/* The number of ranges kept now; for a writer, or a count to show. */
static __inline u_int
arm64_pcie_kept_count(const struct arm64_pcie_kept *k)
{
	u_int i, n;

	for (i = n = 0; i < ARM64_PCIE_KEPT_RANGES_MAX; i++)
		if (k->range[i].start < k->range[i].end)
			n++;
	return (n);
}

static __inline void
arm64_pcie_kept_begin(struct arm64_pcie_kept *k)
{

	__atomic_store_n(&k->seq, k->seq + 1, __ATOMIC_RELAXED);
	__atomic_thread_fence(__ATOMIC_RELEASE);
}

static __inline void
arm64_pcie_kept_end(struct arm64_pcie_kept *k)
{

	__atomic_store_n(&k->seq, k->seq + 1, __ATOMIC_RELEASE);
}

/* Keep [pa, pa + size): one more entry, overlapping or not.  One writer. */
static __inline enum arm64_pcie_kept_result
arm64_pcie_kept_add(struct arm64_pcie_kept *k, uint64_t pa, uint64_t size)
{
	u_int i;

	if (size == 0 || pa + size < pa || pa + size == 0)
		return (ARM64_PCIE_KEPT_INVALID);
	for (i = 0; i < ARM64_PCIE_KEPT_RANGES_MAX; i++) {
		if (k->range[i].start < k->range[i].end)
			continue;
		arm64_pcie_kept_begin(k);
		__atomic_store_n(&k->range[i].start, pa, __ATOMIC_RELAXED);
		__atomic_store_n(&k->range[i].end, pa + size, __ATOMIC_RELAXED);
		arm64_pcie_kept_end(k);
		return (ARM64_PCIE_KEPT_OK);
	}
	return (ARM64_PCIE_KEPT_FULL);
}

/* Release one entry with exactly these bounds.  One writer. */
static __inline enum arm64_pcie_kept_result
arm64_pcie_kept_remove(struct arm64_pcie_kept *k, uint64_t pa, uint64_t size)
{
	u_int i;

	if (size == 0 || pa + size < pa || pa + size == 0)
		return (ARM64_PCIE_KEPT_INVALID);
	for (i = 0; i < ARM64_PCIE_KEPT_RANGES_MAX; i++) {
		if (k->range[i].start != pa || k->range[i].end != pa + size)
			continue;
		arm64_pcie_kept_begin(k);
		__atomic_store_n(&k->range[i].start, 0, __ATOMIC_RELAXED);
		__atomic_store_n(&k->range[i].end, 0, __ATOMIC_RELAXED);
		arm64_pcie_kept_end(k);
		return (ARM64_PCIE_KEPT_OK);
	}
	return (ARM64_PCIE_KEPT_NOT_FOUND);
}

#endif	/* _ARM64_PCIE_KEPT_RANGES_H_ */
