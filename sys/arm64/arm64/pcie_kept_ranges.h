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
 * removes one entry with exactly the bounds of the registration.  A range is
 * whole pages: a mapping maps pages, so the rest of a page that a smaller
 * range covers would be kept along with it.  A reader takes no
 * lock: the table is a sequence lock, so a reader that overlaps a change
 * reads again, unless the machine is stopped, when it answers that the range
 * is kept.  The writers are serialised by the caller.
 */

#ifndef	_ARM64_PCIE_KEPT_RANGES_H_
#define	_ARM64_PCIE_KEPT_RANGES_H_

#include <sys/param.h>
#include <sys/types.h>
#include <sys/errno.h>

/* The one test of whether two ranges overlap, shared with the RAM map. */
#include "pcie_device_mappings.h"

/* The number of ranges that can be kept at once, over all drivers. */
#define	ARM64_PCIE_KEPT_RANGES_MAX	64

/* What a change of the table comes to. */
enum arm64_pcie_kept_result {
	ARM64_PCIE_KEPT_OK = 0,		/* done */
	ARM64_PCIE_KEPT_INVALID,	/* an empty range, or one that wraps */
	ARM64_PCIE_KEPT_UNALIGNED,	/* a range that is not whole pages */
	ARM64_PCIE_KEPT_FULL,		/* the room for ranges is used up */
	ARM64_PCIE_KEPT_NOT_FOUND	/* no registration has these bounds */
};

/* A kept range starts and ends on a page boundary: the unit of a mapping. */
#define	ARM64_PCIE_KEPT_GRANULE		PAGE_SIZE

/* One entry: [start, end); an entry with no room in it is a free slot. */
struct arm64_pcie_kept_range {
	uint64_t	start;
	uint64_t	end;
};

/* The sequence number is odd while a writer is changing the table. */
#define	ARM64_PCIE_KEPT_WRITING		1U

struct arm64_pcie_kept {
	uint32_t			seq;
	uint32_t			high;	/* one past the last slot in use */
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
	case ARM64_PCIE_KEPT_UNALIGNED:
		return (EINVAL);
	case ARM64_PCIE_KEPT_FULL:
		return (ENOSPC);
	case ARM64_PCIE_KEPT_NOT_FOUND:
		return (ENOENT);
	}
	return (EINVAL);
}

/*
 * How a pass over the table ends.  A pass is the answer when no writer
 * changed the table while it was read; if one did, it is made again, unless
 * the machine is stopped: a CPU that a panic or the debugger stopped in the
 * middle of a change leaves the sequence number odd for good, and the table
 * can then not be read.  Of a table that cannot be read the safe answer is
 * that the range is kept, which leaves the attribute that was asked for.
 */
enum arm64_pcie_kept_pass {
	ARM64_PCIE_KEPT_PASS_DONE,	/* the pass is the answer */
	ARM64_PCIE_KEPT_PASS_AGAIN,	/* a writer overlapped: read again */
	ARM64_PCIE_KEPT_PASS_GIVE_UP	/* stopped: the range is kept */
};

/* Did no writer change the table between the two readings of its number? */
static __inline bool
arm64_pcie_kept_stable(uint32_t before, uint32_t after)
{

	return ((before & ARM64_PCIE_KEPT_WRITING) == 0 && before == after);
}

/* What to do with a pass; a stable one is done, whether or not stopped. */
static __inline enum arm64_pcie_kept_pass
arm64_pcie_kept_pass(bool stable, bool stopped)
{

	if (stable)
		return (ARM64_PCIE_KEPT_PASS_DONE);
	return (stopped ? ARM64_PCIE_KEPT_PASS_GIVE_UP :
	    ARM64_PCIE_KEPT_PASS_AGAIN);
}

/*
 * Is the machine stopped?  It is asked once for each pass that has to be
 * made again, never for one that stands, so a caller that counts the calls
 * counts the passes that were made again.
 */
typedef bool (*arm64_pcie_kept_stopped_fn)(void *arg);

/*
 * Does [pa, pa + size) overlap a range that is kept?  Takes no lock, and may
 * be called from any context: a pass that a writer overlapped is made again,
 * until "stopped" (NULL: never) says that the machine is, and then the answer
 * is yes.
 */
static __inline bool
arm64_pcie_kept_overlaps_stoppable(const struct arm64_pcie_kept *k,
    uint64_t pa, uint64_t size, arm64_pcie_kept_stopped_fn stopped, void *arg)
{
	uint32_t before, high;
	bool hit, stable;
	u_int i;

	for (;;) {
		before = __atomic_load_n(&k->seq, __ATOMIC_ACQUIRE);
		hit = false;
		/* Only the slots up to the last one in use; none, mostly. */
		high = MIN(__atomic_load_n(&k->high, __ATOMIC_RELAXED),
		    ARM64_PCIE_KEPT_RANGES_MAX);
		for (i = 0; i < high && !hit; i++)
			hit = arm64_pcie_overlap(pa, size,
			    __atomic_load_n(&k->range[i].start,
			    __ATOMIC_RELAXED),
			    __atomic_load_n(&k->range[i].end,
			    __ATOMIC_RELAXED));
		__atomic_thread_fence(__ATOMIC_ACQUIRE);
		stable = arm64_pcie_kept_stable(before,
		    __atomic_load_n(&k->seq, __ATOMIC_RELAXED));
		switch (arm64_pcie_kept_pass(stable, !stable &&
		    stopped != NULL && stopped(arg))) {
		case ARM64_PCIE_KEPT_PASS_DONE:
			return (hit);
		case ARM64_PCIE_KEPT_PASS_GIVE_UP:
			return (true);
		case ARM64_PCIE_KEPT_PASS_AGAIN:
			break;
		}
	}
}

/* The same, for a caller that is never stopped. */
static __inline bool
arm64_pcie_kept_overlaps(const struct arm64_pcie_kept *k, uint64_t pa,
    uint64_t size)
{

	return (arm64_pcie_kept_overlaps_stoppable(k, pa, size, NULL, NULL));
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

/*
 * Can [pa, pa + size) be kept or released?  Not an empty range, one that
 * wraps, or one that ends at the end of the address space; and whole pages.
 */
static __inline enum arm64_pcie_kept_result
arm64_pcie_kept_check(uint64_t pa, uint64_t size)
{

	if (size == 0 || pa + size < pa || pa + size == 0)
		return (ARM64_PCIE_KEPT_INVALID);
	if (((pa | size) & (ARM64_PCIE_KEPT_GRANULE - 1)) != 0)
		return (ARM64_PCIE_KEPT_UNALIGNED);
	return (ARM64_PCIE_KEPT_OK);
}

/* Keep [pa, pa + size): one more entry, overlapping or not.  One writer. */
static __inline enum arm64_pcie_kept_result
arm64_pcie_kept_add(struct arm64_pcie_kept *k, uint64_t pa, uint64_t size)
{
	enum arm64_pcie_kept_result r;
	u_int i;

	r = arm64_pcie_kept_check(pa, size);
	if (r != ARM64_PCIE_KEPT_OK)
		return (r);
	for (i = 0; i < ARM64_PCIE_KEPT_RANGES_MAX; i++) {
		if (k->range[i].start < k->range[i].end)
			continue;
		arm64_pcie_kept_begin(k);
		__atomic_store_n(&k->range[i].start, pa, __ATOMIC_RELAXED);
		__atomic_store_n(&k->range[i].end, pa + size, __ATOMIC_RELAXED);
		if (i >= k->high)
			__atomic_store_n(&k->high, i + 1, __ATOMIC_RELAXED);
		arm64_pcie_kept_end(k);
		return (ARM64_PCIE_KEPT_OK);
	}
	return (ARM64_PCIE_KEPT_FULL);
}

/* Release one entry with exactly these bounds.  One writer. */
static __inline enum arm64_pcie_kept_result
arm64_pcie_kept_remove(struct arm64_pcie_kept *k, uint64_t pa, uint64_t size)
{
	enum arm64_pcie_kept_result r;
	u_int high, i;

	r = arm64_pcie_kept_check(pa, size);
	if (r != ARM64_PCIE_KEPT_OK)
		return (r);
	for (i = 0; i < ARM64_PCIE_KEPT_RANGES_MAX; i++) {
		if (k->range[i].start != pa || k->range[i].end != pa + size)
			continue;
		arm64_pcie_kept_begin(k);
		__atomic_store_n(&k->range[i].start, 0, __ATOMIC_RELAXED);
		__atomic_store_n(&k->range[i].end, 0, __ATOMIC_RELAXED);
		/* The scan ends at the last slot in use again. */
		high = k->high;
		while (high > 0 && k->range[high - 1].start >=
		    k->range[high - 1].end)
			high--;
		__atomic_store_n(&k->high, high, __ATOMIC_RELAXED);
		arm64_pcie_kept_end(k);
		return (ARM64_PCIE_KEPT_OK);
	}
	return (ARM64_PCIE_KEPT_NOT_FOUND);
}

#endif	/* _ARM64_PCIE_KEPT_RANGES_H_ */
