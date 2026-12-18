/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 */

/* Exercise /dev/pci's BAR decision and SG fault through the stage 1 PTE. */
#include <sys/param.h>
#include <stdint.h>
#include <stdlib.h>
#include <atf-c.h>

typedef char vm_memattr_t;
#define _KERNEL
#include <arm64/include/vm.h>
#undef _KERNEL
#include <arm64/include/pte.h>
#include <arm64/arm64/pcie_machdep_attrs.h>

/* Only the fields touched by the extracted kernel code. */
typedef uint64_t vm_paddr_t;
typedef unsigned int vm_prot_t;
enum { VM_PROT_READ = 1, VM_PROT_WRITE = 2 };
enum { PCIIO_BAR_MMAP_RW = 1 };
enum { PG_FICTITIOUS = 1, VPO_UNMANAGED = 4 };
enum { PQ_NONE, VPB_CURTHREAD_EXCLUSIVE, PM_STAGE1 };
struct pci_bar_mmap {
	unsigned int pbm_flags;
	vm_memattr_t pbm_memattr;
};
struct object {
	vm_memattr_t memattr;
	struct { struct { bool sgp_readonly; } sgp; } un_pager;
};
typedef struct { int pm_stage; } *pmap_t;
typedef struct {
	vm_paddr_t phys_addr;
	unsigned int flags, oflags, busy_lock, ref_count;
	struct { int queue; } a;
	struct { vm_memattr_t pv_memattr; } md;
} *vm_page_t;
static struct pcie_attrs pcie_attrs;
static bool pcie_device_mappings_state = true;
struct pcie_range { vm_paddr_t pa; vm_size_t size; };
static bool
pcie_range_left_alone(void *arg)
{
	struct pcie_range *range = arg;

	/* A retained page follows the window. */
	return (range->pa == PAGE_SIZE);
}

#define VM_PAGE_TO_PHYS(m)	((m)->phys_addr)
#define uma_zalloc(zone, flags)	calloc(1, sizeof(*m))
#define pmap_page_init(m)	((m)->md.pv_memattr = VM_MEMATTR_DEFAULT)
#define pmap_change_attr(va, size, attr)	(0)
#define panic(...)	abort()

#include "bar_path.inc"

static void
check_bar(unsigned int flags, vm_memattr_t request, vm_memattr_t expected)
{
	struct pci_bar_mmap bar = { .pbm_flags = flags, .pbm_memattr = request };
	struct object object = { 0 };
	__typeof__(*(pmap_t)NULL) pmap = { .pm_stage = PM_STAGE1 };
	vm_page_t page;
	pt_entry_t pte;

	pcie_machdep_attrs_arm64(&pcie_attrs);
	bar_map(&bar, &object);
	ATF_CHECK_EQ(expected, bar.pbm_memattr);
	page = bar_fault(&object, 0);
	pte = pmap_pte_memattr(&pmap, page->md.pv_memattr);
	ATF_CHECK_EQ(ATTR_S1_IDX(expected), pte & ATTR_S1_IDX_MASK);
	free(page);
	page = bar_fault(&object, PAGE_SIZE);
	ATF_CHECK_EQ(request, page->md.pv_memattr);
	free(page);
}

ATF_TC_WITHOUT_HEAD(bar_readonly_wc);
ATF_TC_BODY(bar_readonly_wc, tc)
{

	check_bar(0, VM_MEMATTR_WRITE_COMBINING, VM_MEMATTR_UNCACHEABLE);
	check_bar(PCIIO_BAR_MMAP_RW, VM_MEMATTR_WRITE_COMBINING,
	    VM_MEMATTR_DEVICE_BULK);
	check_bar(0, VM_MEMATTR_UNCACHEABLE, VM_MEMATTR_DEVICE_BULK);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, bar_readonly_wc);
	return (atf_no_error());
}
