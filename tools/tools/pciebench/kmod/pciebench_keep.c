/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the kernel says about the mappings of a window: the attribute a mapping
 * got, and the kept range that makes the mappings of a window what the caller
 * asked for.  A kernel with Device mappings of windows (pcie_device_mappings)
 * has both; the header of a kernel without them has neither, and the module
 * then says "unknown" and refuses to keep.  Nothing here touches a device.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>

#include <vm/vm.h>
#include <vm/pmap.h>

#ifdef __aarch64__
#include <machine/md_var.h>
#include <machine/pte.h>
#endif

#include "pciebench_kmod.h"

/*
 * The kept ranges, under the name of the kernel: pcie_keep_range() where the
 * series is platform-independent (any architecture), arm64_pcie_keep_range()
 * where it was an arm64 file, none on a base kernel.  One condition for every
 * use of them in this file.
 */
#if __has_include(<dev/pci/pcie_device_mappings.h>)
#include <dev/pci/pcie_device_mappings.h>
#define	PB_KERNEL_HAS_KEPT_RANGES	1
#define	pb_keep_range(pa, len)		pcie_keep_range((pa), (len))
#define	pb_release_range(pa, len)	pcie_release_range((pa), (len))
#elif defined(__aarch64__) && defined(VM_MEMATTR_DEVICE_BULK)
#define	PB_KERNEL_HAS_KEPT_RANGES	1
#define	pb_keep_range(pa, len)		arm64_pcie_keep_range((pa), (len))
#define	pb_release_range(pa, len)	arm64_pcie_release_range((pa), (len))
#endif

/* The attribute of a mapping is read from the arm64 page table entry. */
#if defined(__aarch64__) && defined(VM_MEMATTR_DEVICE_BULK)
#define	PB_KERNEL_HAS_PTE	1
#endif

bool
pb_have_keep(void)
{

#ifdef PB_KERNEL_HAS_KEPT_RANGES
	return (true);
#else
	return (false);
#endif
}

/*
 * The attribute a mapping got, as a word: the kernel's own name of the index
 * in the page table entry of its first page.
 */
void
pb_granted(const void *base, char *word, size_t len)
{
#ifdef PB_KERNEL_HAS_PTE
	pt_entry_t pte = pmap_kernel_pte((vm_offset_t)base);
	const char *name = NULL;

	if (pte != 0)
		name = vm_memattr_name((vm_memattr_t)((pte &
		    ATTR_S1_IDX_MASK) >> ATTR_S1_IDX_SHIFT));
	strlcpy(word, name != NULL ? name : PB_GRANTED_UNKNOWN, len);
#else
	(void)base;
	strlcpy(word, PB_GRANTED_UNKNOWN, len);
#endif
}

/*
 * Keep the range of the BAR for the run: 0 or an errno, status says why.  A
 * kernel without kept ranges never gets here (the plan and the input refuse
 * it first); the stub is for the compiler.
 */
int
pb_keep_bar(vm_paddr_t pa, vm_size_t barlen)
{
#ifdef PB_KERNEL_HAS_KEPT_RANGES
	int error = pb_keep_range(pa, barlen);

	if (error != 0)
		snprintf(pb.status, sizeof(pb.status), "error: the range of "
		    "the BAR could not be kept (error %d: %s); set keep to off "
		    "to run without it", error, pb_errno_word(error));
	return (error);
#else
	(void)pa;
	(void)barlen;
	return (EOPNOTSUPP);
#endif
}

/*
 * Release the range of the BAR: 0, or an errno (the range is then still kept).
 * The caller says so in the status, after the measure's own, with
 * pb_release_status.
 */
int
pb_release_bar(vm_paddr_t pa, vm_size_t barlen)
{
#ifdef PB_KERNEL_HAS_KEPT_RANGES
	return (pb_release_range(pa, barlen));
#else
	(void)pa;
	(void)barlen;
	return (0);
#endif
}

/* The errnos that the kept-range calls give, as words. */
const char *
pb_errno_word(int error)
{

	switch (error) {
	case EINVAL:
		return ("not a whole-page range of a window");
	case ENOSPC:
		return ("no room for another kept range");
	case ENOENT:
		return ("no such kept range");
	default:
		return ("see errno(2)");
	}
}

/*
 * The BARs held across runs, so that a program that maps them between two runs
 * gets the attributes it asks for.  The table is guarded by the topology lock.
 */
static struct hold_entry pb_held[HOLD_TABLE_MAX];

/* Is the range of the BAR of the inputs held? */
bool
pb_hold_get(void)
{
	device_t dev;
	vm_paddr_t pa;
	vm_size_t len;
	bool held = false;

	bus_topo_lock();
	if (pb_find_bar(&dev, &pa, &len) == 0)
		held = hold_has(pb_held, nitems(pb_held), pa, len);
	bus_topo_unlock();
	return (held);
}

/* Hold or release the range of the BAR of the inputs; status says why not. */
int
pb_hold_set(enum pb_keep want)
{
	device_t dev;
	vm_paddr_t pa;
	vm_size_t len;
	int error;

	/* Releasing what a kernel without kept ranges never held is no error. */
	if (want == PB_KEEP_ON && !pb_have_keep()) {
		strlcpy(pb.status, PB_KEEP_ABSENT_STATUS, sizeof(pb.status));
		return (EOPNOTSUPP);
	}
	bus_topo_lock();
	error = pb_find_bar(&dev, &pa, &len);
	if (error == 0 && want == PB_KEEP_ON) {
		switch (hold_add(pb_held, nitems(pb_held), pa, len)) {
		case HOLD_FULL:
			strlcpy(pb.status, "error: too many BARs are held; set "
			    "hold to off for one of them first", sizeof(pb.status));
			error = ENOSPC;
			break;
		case HOLD_ADDED:
			error = pb_keep_bar(pa, len);
			if (error != 0)
				(void)hold_remove(pb_held, nitems(pb_held), pa,
				    len);
			break;
		default:
			break;
		}
	} else if (error == 0) {
		/* The entry stays until the release has worked. */
		if (hold_has(pb_held, nitems(pb_held), pa, len)) {
			error = pb_release_bar(pa, len);
			if (error == 0)
				(void)hold_remove(pb_held, nitems(pb_held), pa,
				    len);
			else
				pb_release_status(pb.status, sizeof(pb.status),
				    0, error, pb_errno_word(error));
		}
	}
	if (error == 0)
		strlcpy(pb.status, "ok", sizeof(pb.status));
	bus_topo_unlock();
	return (error);
}

/* At unload: every range that is held is released. */
void
pb_hold_release_all(void)
{

	bus_topo_lock();
	for (size_t i = 0; i < nitems(pb_held); i++) {
		if (!pb_held[i].used)
			continue;
		pb_release_bar((vm_paddr_t)pb_held[i].pa,
		    (vm_size_t)pb_held[i].len);
		pb_held[i].used = false;
	}
	bus_topo_unlock();
}
