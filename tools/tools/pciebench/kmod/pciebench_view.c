/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the module measures about reads through a window that cannot be written:
 * the read-only view of a mapping that the kernel may give (pcie_window_protect),
 * the sixteen-byte load pass, the copies out of a window, and the self-test of
 * the kernel's refusals.  A kernel without the view says so and the module
 * measures the mapping as it is.  Only reads: nothing here stores to a window.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/malloc.h>
#include <sys/time.h>

#include <vm/vm.h>
#include <vm/pmap.h>

#ifdef __aarch64__
#include <machine/md_var.h>
#include <machine/pte.h>
#endif

#include "pciebench_kmod.h"
#include "copyshape.h"

#if __has_include(<dev/pci/pcie_device_mappings.h>)
#include <dev/pci/pcie_device_mappings.h>
#endif
/*
 * The read view: the pcie_device_mappings of a kernel that gives a mapping that
 * cannot write the architecture's read attribute names its function
 * pcie_window_protect() and says so with this macro.
 */
#ifdef PCIE_HAVE_WINDOW_PROTECT
#define	PB_KERNEL_HAS_VIEW	1
#endif
#if __has_include(<dev/pci/pcie_window_copy.h>)
#include <dev/pci/pcie_window_copy.h>
#define	PB_KERNEL_HAS_COPY_FRAMEWORK	1
#endif

/* The loads per iteration of the sixteen-byte pass. */
#define	PB_LDP_UNROLL		4
/* The shapes of the copies out of a window, against a buffer of RAM. */
static const unsigned int pb_from_window_offset[] = {
	COPY_WINDOW_OFFSET_0, COPY_WINDOW_OFFSET_1, COPY_WINDOW_OFFSET_15,
};
static const unsigned int pb_from_ram_offset[] = {
	COPY_RAM_OFFSET_0, COPY_RAM_OFFSET_8,
};

bool
pb_have_view(void)
{

#ifdef PB_KERNEL_HAS_VIEW
	return (true);
#else
	return (false);
#endif
}

const char *
pb_copy_framework_word(void)
{

#ifdef PB_KERNEL_HAS_COPY_FRAMEWORK
	return (PB_COPY_FRAMEWORK_YES);
#else
	return (PB_COPY_FRAMEWORK_NO);
#endif
}

int
pb_view_set(void *va, vm_size_t size, enum pb_view view)
{
#ifdef PB_KERNEL_HAS_VIEW
	return (pcie_window_protect(va, size, view == PB_VIEW_READ ?
	    VM_PROT_READ : VM_PROT_READ | VM_PROT_WRITE));
#else
	(void)va;
	(void)size;
	(void)view;
	return (EOPNOTSUPP);
#endif
}

#ifdef __aarch64__
static uint64_t
pb_ldp(uintptr_t a)
{
	uint64_t x0, x1;

	__asm__ __volatile__("ldp %0, %1, [%2]" : "=r" (x0), "=r" (x1) :
	    "r" (a) : "memory");
	return (x0 ^ x1);
}
#endif

/*
 * One pass of sixteen-byte loads, a pair of registers each, over a mapping; 0
 * and no pass where the architecture has no such load.
 */
uint64_t
pb_pass_ldp16(const void *base, vm_size_t size, bool *ran)
{
	uint64_t sum = 0;

	*ran = false;
#ifdef __aarch64__
	for (vm_size_t off = 0; off + PB_LDP_UNROLL * COPY_ALIGN <= size;
	    off += PB_LDP_UNROLL * COPY_ALIGN)
		for (u_int k = 0; k < PB_LDP_UNROLL; k++)
			sum += pb_ldp((uintptr_t)base + off + k * COPY_ALIGN);
	*ran = true;
#else
	(void)base;
	(void)size;
#endif
	return (sum);
}

static uint64_t
pb_view_now_ns(void)
{
	struct timespec ts;

	nanouptime(&ts);
	return ((uint64_t)ts.tv_sec * UNIT_NS_PER_SEC + (uint64_t)ts.tv_nsec);
}

/* A copy out of a window into RAM: the window is the source. */
static void
pb_copy_out(void *ram, const void *window, size_t n)
{

#ifdef PB_KERNEL_HAS_COPY_FRAMEWORK
	pcie_window_copy_from(ram, window, n);
#else
	memcpy(ram, window, n);
#endif
}

/*
 * The copies out of a window into RAM, at every offset of the window against
 * every offset of the buffer: the rate of the shapes whose two ends match
 * modulo sixteen and of those that do not, and the accesses the kernel served
 * for the copies in each.  The copy is the kernel's: the framework copy where
 * the kernel has one, memcpy() where it does not.
 */
void
pb_copy_from_window(const void *base, vm_size_t size, void *ram,
    struct pb_copy_rates *r)
{
	uint64_t bytes[2] = { 0, 0 }, ns[2] = { 0, 0 }, t0, fix0;
	unsigned int cls;
	enum align_fixup fixup = pb_fixup_state();

	*r = (struct pb_copy_rates){ .kibps = { 0 } };
	if (size < COPY_BYTES + COPY_ALIGN)
		return;
	for (size_t w = 0; w < nitems(pb_from_window_offset); w++) {
		for (size_t m = 0; m < nitems(pb_from_ram_offset); m++) {
			if (!align_copy_allowed(fixup, pb_from_window_offset[w],
			    pb_from_ram_offset[m]))
				continue;
			cls = copy_ends_match(pb_from_window_offset[w],
			    pb_from_ram_offset[m]) ? PB_COPY_MATCHED :
			    PB_COPY_MISMATCHED;
			fix0 = pb_fixups();
			t0 = pb_view_now_ns();
			pb_copy_out((char *)ram + pb_from_ram_offset[m],
			    (const char *)base + pb_from_window_offset[w],
			    COPY_BYTES);
			ns[cls] += pb_view_now_ns() - t0;
			bytes[cls] += COPY_BYTES;
			r->fixups[cls] += pb_fixups() - fix0;
		}
	}
	for (cls = 0; cls < PB_COPY_CLASSES; cls++)
		r->kibps[cls] = ns[cls] == 0 ? 0 : bytes[cls] /
		    UNIT_BYTES_PER_KIB * UNIT_NS_PER_SEC / ns[cls];
}

#ifdef PB_KERNEL_HAS_VIEW
/* Is the first page of the mapping of the PTE a page that cannot be written? */
static bool
pb_view_is_read_only(const void *base)
{
#if defined(__aarch64__) && defined(VM_MEMATTR_DEVICE_BULK)
	pt_entry_t pte = pmap_kernel_pte((vm_offset_t)base);

	return (pte != 0 && (pte & ATTR_S1_AP_RW_BIT) != 0);
#else
	(void)base;
	return (true);
#endif
}
#endif

/*
 * The self-test of the kernel's refusals, on the mapping of the window that was
 * named: the view of RAM is refused, the view of a window that is made writable
 * with a bare change of protection is refused, and a change of attribute leaves
 * a read view read-only.  Only changes of protection and of attribute of a
 * kernel mapping that this function made; nothing is stored.
 */
void
pb_selftest_run(vm_paddr_t pa, vm_size_t size)
{
#ifdef PB_KERNEL_HAS_VIEW
	void *ram, *base;
	int error;

	ram = malloc(size, M_PCIEBENCH, M_WAITOK | M_ZERO);
	error = pcie_window_protect(ram, size, VM_PROT_READ);
	/*
	 * A kernel that wrongly accepts the view has made a malloc'd buffer
	 * read-only: put it back before it is freed, or the free writes through
	 * a mapping that cannot write.
	 */
	if (error == 0)
		(void)pb_view_set(ram, size, PB_VIEW_READ_WRITE);
	free(ram, M_PCIEBENCH);
	if (error != EINVAL) {
		strlcpy(pb.selftest, PB_SELFTEST_RAM_ACCEPTED,
		    sizeof(pb.selftest));
		return;
	}
	base = pmap_mapdev_attr(pa, size, VM_MEMATTR_WRITE_COMBINING);
	if (base == NULL) {
		strlcpy(pb.selftest, PB_SELFTEST_NO_MAP, sizeof(pb.selftest));
		return;
	}
	strlcpy(pb.selftest, PB_SELFTEST_OK, sizeof(pb.selftest));
	if (pb_view_set(base, size, PB_VIEW_READ) != 0) {
		strlcpy(pb.selftest, PB_SELFTEST_NO_VIEW, sizeof(pb.selftest));
	} else if (pmap_change_prot(base, size,
	    VM_PROT_READ | VM_PROT_WRITE) != EINVAL) {
		strlcpy(pb.selftest, PB_SELFTEST_BARE_PROT,
		    sizeof(pb.selftest));
	} else if (pmap_change_attr(base, size,
	    VM_MEMATTR_WRITE_COMBINING) == 0 && !pb_view_is_read_only(base)) {
		strlcpy(pb.selftest, PB_SELFTEST_ATTR_WRITABLE,
		    sizeof(pb.selftest));
	}
	(void)pb_view_set(base, size, PB_VIEW_READ_WRITE);
	pmap_unmapdev(base, size);
#else
	(void)pa;
	(void)size;
	strlcpy(pb.selftest, PB_SELFTEST_ABSENT, sizeof(pb.selftest));
#endif
}

/*
 * The self-test of the window that the inputs name: the checks of the kernel's
 * refusals, with the topology lock held while the window is mapped.
 */
int
pb_selftest(void)
{
	device_t dev;
	vm_paddr_t pa;
	vm_size_t len;
	int error;

	strlcpy(pb.selftest, PB_SELFTEST_NOT_RUN, sizeof(pb.selftest));
	bus_topo_lock();
	error = pb_find_bar(&dev, &pa, &len);
	if (error == 0)
		pb_selftest_run(pa, PAGE_SIZE);
	bus_topo_unlock();
	if (error != 0)
		strlcpy(pb.selftest, pb.status, sizeof(pb.selftest));
	return (error);
}
