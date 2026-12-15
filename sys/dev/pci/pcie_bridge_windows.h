/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The memory windows of a host bridge that is left as it was asked on a machine
 * whose mappings are Device ones: the per-bridge opt-out of the rule of
 * pcie_device_mappings(4).  The windows are the ones that the firmware gives
 * the bridge, read at attach and never a constant, and each is kept with the
 * ranges that drivers keep.  Pure, so that it can be tested from userland.
 */

#ifndef	_DEV_PCI_PCIE_BRIDGE_WINDOWS_H_
#define	_DEV_PCI_PCIE_BRIDGE_WINDOWS_H_

#include <sys/types.h>

#include <dev/pci/pcie_kept_ranges.h>
#include <dev/pci/pcie_platform.h>

/* The most memory windows of one host bridge that are kept. */
#define	PCIE_BRIDGE_WINDOWS_MAX	8

/* The windows of one host bridge, as whole pages, and whether they are kept. */
struct pcie_bridge_windows {
	u_int		n;			/* the windows in "range" */
	bool		kept;			/* they are in the kept table */
	struct {
		uint64_t	start;
		uint64_t	size;
	} range[PCIE_BRIDGE_WINDOWS_MAX];
};

/*
 * Does a bridge keep its windows?  Only where a platform claims the machine,
 * which is what turns the mappings on by itself, and this bridge's platforms
 * say as asked of its windows: a bridge that a platform wants as Device
 * mappings, and every bridge of a machine that only the knob turned on, is
 * mapped by the rule.
 */
static __inline bool
pcie_bridge_wants_keep(bool machine_claimed, enum pcie_windows windows)
{

	return (machine_claimed && windows == PCIE_WINDOWS_AS_ASKED);
}

/* What the addition of a window of the firmware comes to. */
enum pcie_bridge_window_result {
	PCIE_BRIDGE_WINDOW_ADDED = 0,	/* the window is in the table */
	PCIE_BRIDGE_WINDOW_EMPTY,	/* it has no length: nothing to keep */
	PCIE_BRIDGE_WINDOW_INVALID,	/* it wraps the address space, or ends at its top */
	PCIE_BRIDGE_WINDOW_FULL		/* the table has no room for it */
};

/*
 * Add the window that an address space descriptor of the firmware gives:
 * "bus_min" is its start on the bridge's side, "length" its length, and
 * "translation" the offset that makes the start a physical address of the CPU
 * (the TranslationOffset of the descriptor).  The window is made whole pages,
 * the start down and the end up, so that it is kept as far as it goes and a
 * little more.  A window with no length is skipped, as firmware's placeholders
 * are; one that wraps the address space, or ends at the end of it, is invalid.
 * Nothing is added unless the answer is PCIE_BRIDGE_WINDOW_ADDED.
 */
static __inline enum pcie_bridge_window_result
pcie_bridge_windows_add(struct pcie_bridge_windows *w, uint64_t bus_min,
    uint64_t length, uint64_t translation)
{
	uint64_t min, max, start, end;

	if (length == 0)
		return (PCIE_BRIDGE_WINDOW_EMPTY);
	min = bus_min + translation;
	max = min + (length - 1);
	if (min < bus_min || max < min ||
	    max >= UINT64_MAX - (PCIE_KEPT_GRANULE - 1))
		return (PCIE_BRIDGE_WINDOW_INVALID);
	if (w->n >= PCIE_BRIDGE_WINDOWS_MAX)
		return (PCIE_BRIDGE_WINDOW_FULL);
	start = min & ~((uint64_t)PCIE_KEPT_GRANULE - 1);
	end = (max + PCIE_KEPT_GRANULE) & ~((uint64_t)PCIE_KEPT_GRANULE - 1);
	w->range[w->n].start = start;
	w->range[w->n].size = end - start;
	w->n++;
	return (PCIE_BRIDGE_WINDOW_ADDED);
}

/* Keep one range, or give one back: 0 or an errno, as the kernel's do. */
typedef int (*pcie_bridge_range_fn)(uint64_t pa, uint64_t size);

/*
 * Keep every window.  The first that is refused ends it with its error, and
 * the windows that were kept before it are given back, so that a bridge keeps
 * all of its windows or none.
 */
static __inline int
pcie_bridge_windows_keep(struct pcie_bridge_windows *w,
    pcie_bridge_range_fn keep, pcie_bridge_range_fn release)
{
	u_int i;
	int error;

	for (i = 0; i < w->n; i++) {
		error = keep(w->range[i].start, w->range[i].size);
		if (error != 0) {
			while (i-- > 0)
				(void)release(w->range[i].start,
				    w->range[i].size);
			return (error);
		}
	}
	w->kept = w->n != 0;
	return (0);
}

/* Give back the windows that were kept, and no other. */
static __inline void
pcie_bridge_windows_release(struct pcie_bridge_windows *w,
    pcie_bridge_range_fn release)
{
	u_int i;

	if (!w->kept)
		return;
	for (i = 0; i < w->n; i++)
		(void)release(w->range[i].start, w->range[i].size);
	w->kept = false;
}

#ifdef	_KERNEL
/*
 * Keep the memory windows of the host bridge whose ACPI node is "handle" (read
 * from its _CRS now), if "r", what the platforms say of it, asks for it and a
 * platform claims the machine.  The caller keeps "w" with the bridge and gives
 * it back with pcie_bridge_windows_release() when the bridge goes, or with
 * pcie_bridge_windows_give_back() when its attach fails after this.  Where a
 * window cannot be kept the console says so and the bridge is mapped by the
 * rule.
 */
void	pcie_bridge_windows_attach(struct _device *dev, void *handle,
	    const struct pcie_bridge_resolved *r,
	    struct pcie_bridge_windows *w);
/* Give back the windows that were kept for a bridge whose attach failed. */
void	pcie_bridge_windows_give_back(struct pcie_bridge_windows *w);
#endif

#endif	/* _DEV_PCI_PCIE_BRIDGE_WINDOWS_H_ */
