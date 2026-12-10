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

bool
pb_have_keep(void)
{

#ifdef VM_MEMATTR_DEVICE_BULK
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
#ifdef VM_MEMATTR_DEVICE_BULK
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

/* Keep the range of the BAR for the run: 0 or an errno, status says why. */
int
pb_keep_bar(vm_paddr_t pa, vm_size_t barlen)
{
#ifdef VM_MEMATTR_DEVICE_BULK
	int error = arm64_pcie_keep_range(pa, barlen);

	if (error != 0)
		snprintf(pb.status, sizeof(pb.status), "error: the range of "
		    "the BAR could not be kept (error %d: %s); set keep to off "
		    "to run without it", error, pb_errno_word(error));
	return (error);
#else
	(void)pa;
	(void)barlen;
	strlcpy(pb.status, PB_KEEP_ABSENT_STATUS, sizeof(pb.status));
	return (EOPNOTSUPP);
#endif
}

/*
 * Release the range of the BAR: 0, or an errno with the status saying so (the
 * range is then still kept, and the run fails rather than say it went well).
 */
int
pb_release_bar(vm_paddr_t pa, vm_size_t barlen)
{
#ifdef VM_MEMATTR_DEVICE_BULK
	int error = arm64_pcie_release_range(pa, barlen);

	if (error != 0)
		snprintf(pb.status, sizeof(pb.status), "error: the kept range "
		    "of the BAR could not be released (error %d: %s)", error,
		    pb_errno_word(error));
	return (error);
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
