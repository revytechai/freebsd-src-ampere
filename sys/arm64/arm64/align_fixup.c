/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* Emulates misaligned kernel accesses to Device memory; see ampere_altra(4). */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/sysctl.h>
#include <sys/time.h>

#include <vm/vm.h>
#include <vm/pmap.h>

#include <machine/armreg.h>
#include <machine/frame.h>
#include <machine/cpu.h>
#include <machine/vmparam.h>
#include <machine/md_var.h>

#include "align_fixup_emul.h"

SYSCTL_DECL(_machdep_pcie_device_mappings);

/*
 * The console says that the fixup declined an access, and why, at most this
 * many times in a second: the usual panic report follows the first one.
 */
#define	AF_DECLINED_LINES_PER_SECOND	1

static struct timeval arm64_align_declined_last;
static int arm64_align_declined_pps;

/* The count of the emulated accesses; it only ever grows. */
static uint64_t arm64_align_fixup_count;
SYSCTL_U64(_machdep_pcie_device_mappings, OID_AUTO, align_fixups,
    CTLFLAG_RD | CTLFLAG_MPSAFE, &arm64_align_fixup_count, 0,
    "The misaligned kernel accesses that were emulated");

/* The Device attributes are Device, the Normal ones are not. */
CTASSERT((MAIR_DEVICE_nGnRE & AF_MAIR_DEVICE_TYPE_MASK) == 0);
CTASSERT((MAIR_DEVICE_nGnRnE & AF_MAIR_DEVICE_TYPE_MASK) == 0);
CTASSERT((MAIR_NORMAL_NC & AF_MAIR_DEVICE_TYPE_MASK) != 0);
CTASSERT((MAIR_NORMAL_WB & AF_MAIR_DEVICE_TYPE_MASK) != 0);

/* The copy below covers tf_x (x0 to x29) and the link register. */
CTASSERT(nitems(((struct trapframe *)0)->tf_x) == AF_REG_LR);

/* Is addr Device memory?  Asks the MMU, with the access type that faulted. */
static int
kern_align_isdev(uint64_t addr, int write, void *arg __unused)
{
	uint64_t par;

	par = write ? arm64_address_translate_s1e1w(addr) :
	    arm64_address_translate_s1e1r(addr);
	if (!PAR_SUCCESS(par))
		return (0);
	return (af_attr_is_device(par >> PAR_ATTR_SHIFT));
}

/* Says that the fixup declined an access and why, if the rate allows it. */
static void
kern_align_declined(const struct trapframe *frame, uint64_t far,
    enum af_refusal why)
{

	if (!ppsratecheck(&arm64_align_declined_last,
	    &arm64_align_declined_pps, AF_DECLINED_LINES_PER_SECOND))
		return;
	printf("alignment fault at %#lx (pc %#lx) not emulated: %s; "
	    "see ampere_altra(4)\n", far, frame->tf_elr, af_refusal_text(why));
}

int
arm64_kern_align_fixup(struct trapframe *frame, uint64_t far)
{
	enum af_refusal why;
	struct af_fault f;
	uint32_t insn;
	u_int i;

	if (!arm64_pcie_device_mappings_active())
		return (0);
	if (!af_kern_pc_ok(frame->tf_elr, VM_MIN_KERNEL_ADDRESS)) {
		kern_align_declined(frame, far, AF_REFUSE_PC);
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
	    kern_align_isdev, NULL, &why)) {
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
