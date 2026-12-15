/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Emulates misaligned kernel accesses to Device memory; see
 * pcie_device_mappings(4).
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/sysctl.h>
#include <sys/time.h>

#include <vm/vm.h>
#include <vm/pmap.h>

#include <machine/armreg.h>
#include <machine/pte.h>
#include <machine/frame.h>
#include <machine/cpu.h>
#include <machine/vmparam.h>
#include <machine/md_var.h>

#include <dev/pci/pcie_device_mappings.h>

#include "align_fixup_emul.h"

SYSCTL_DECL(_hw_pci_device_mappings);

static struct timeval arm64_align_declined_last;
static int arm64_align_declined_pps;

/* The count of the emulated accesses; it only ever grows. */
static uint64_t arm64_align_fixup_count;
SYSCTL_U64(_hw_pci_device_mappings, OID_AUTO, align_fixups,
    CTLFLAG_RD | CTLFLAG_MPSAFE, &arm64_align_fixup_count, 0,
    "The misaligned kernel accesses that were emulated");

/* The named fields of an entry are those of the kernel's own page tables. */
CTASSERT(AF_PTE_VALID == ATTR_DESCR_VALID);
CTASSERT(AF_PTE_ATTRINDX_SHIFT == ATTR_S1_IDX_SHIFT);
CTASSERT(AF_PTE_ATTRINDX_MASK == ATTR_S1_IDX_MASK);
CTASSERT(AF_PTE_READ_ONLY == ATTR_S1_AP(ATTR_S1_AP_RO));

/* The attribute index of a bulk window is one that an entry can hold. */
CTASSERT(VM_MEMATTR_DEVICE_BULK <= (ATTR_S1_IDX_MASK >> ATTR_S1_IDX_SHIFT));

/* The copy below covers tf_x (x0 to x29) and the link register. */
CTASSERT(nitems(((struct trapframe *)0)->tf_x) == AF_REG_LR);

/*
 * Is addr in a Device mapping of a bulk window?  Reads the translation table
 * entry of the kernel for it, without a lock, as pmap_kextract() does: a
 * mapping is stable while an access to it is legal.
 */
static int
kern_align_is_bulk(uint64_t addr, int write, void *arg __unused)
{

	return (af_pte_is_bulk(pmap_kernel_pte(addr), write,
	    VM_MEMATTR_DEVICE_BULK));
}

/* Says that the fixup declined an access and why, if the rate allows it. */
static void
kern_align_declined(const struct trapframe *frame, uint64_t far,
    enum af_refusal why)
{

	if (!ppsratecheck(&arm64_align_declined_last,
	    &arm64_align_declined_pps, AF_DECLINED_LINES_PER_SECOND))
		return;
	printf(AF_DECLINED_FMT, (uintmax_t)far, (uintmax_t)frame->tf_elr,
	    af_refusal_text(why));
}

int
arm64_kern_align_fixup(struct trapframe *frame, uint64_t far)
{
	enum af_refusal why;
	struct af_fault f;
	uint32_t insn;
	u_int i;

	if (!pcie_device_mappings_active())
		return (0);
	why = af_kern_pc_why(frame->tf_elr, VM_MIN_KERNEL_ADDRESS);
	if (why != AF_REFUSE_NONE) {
		kern_align_declined(frame, far, why);
		return (0);
	}
	insn = *(uint32_t *)frame->tf_elr;

	for (i = 0; i < AF_REG_LR; i++)
		f.regs.x[i] = frame->tf_x[i];
	f.regs.x[AF_REG_LR] = frame->tf_lr;
	f.regs.sp = frame->tf_sp;
	f.elr = frame->tf_elr;
	f.far = far;
	if (!af_fixup_fault(&f, insn, af_zva_block_bytes(dczva_line_size),
	    kern_align_is_bulk, NULL, &why)) {
		kern_align_declined(frame, far, why);
		return (0);
	}
	for (i = 0; i < AF_REG_LR; i++)
		frame->tf_x[i] = f.regs.x[i];
	frame->tf_lr = f.regs.x[AF_REG_LR];
	frame->tf_sp = f.regs.sp;
	frame->tf_elr = f.elr;

	atomic_add_64(&arm64_align_fixup_count, 1);
	return (1);
}
