/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Kernel alignment-fault fixup for arm64.
 *
 * On some platforms a PCIe BAR that a driver maps write-combining must
 * be mapped Device-nGnRE instead, and on Device memory every unaligned
 * access, and every DC ZVA, takes an alignment fault.  This emulates
 * those accesses for kernel-mode general-purpose register loads and
 * stores:
 *
 *   LDR/STR (immediate, unscaled, pre/post-index, register offset),
 *   all sizes, sign-extending loads, PRFM (skipped),
 *   LDP/STP/LDNP/STNP/LDPSW (offset, pre/post-index), and DC ZVA.
 *
 * Each emulated access is split into naturally aligned pieces, so the
 * PCIe side sees contiguous byte enables.  Anything else still panics, and
 * so does an access whose decoded address is not the faulting address or
 * whose target is not Device memory (see align_fixup_emul.h).
 *
 * The fixup is on where the platform needs it (the quirk align_fixup),
 * where the forced device mappings are in effect (a Device mapping
 * faults without it), and where the operator asks for it.  It is on
 * before the operator can turn it off: an unaligned access to Device
 * memory would panic the kernel.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/platform_quirks.h>

#include <vm/vm.h>
#include <vm/pmap.h>

#include <machine/armreg.h>
#include <machine/frame.h>
#include <machine/cpu.h>
#include <machine/vmparam.h>
#include <machine/md_var.h>

#include "align_fixup_emul.h"

/*
 * The count of the accesses that were emulated.  It is counted with the
 * unsigned 64-bit atomic add of the kernel, so that the count only ever
 * grows.
 */
static uint64_t arm64_align_fixup_count;
SYSCTL_U64(_machdep, OID_AUTO, align_fixup_count,
    CTLFLAG_RD | CTLFLAG_MPSAFE,
    &arm64_align_fixup_count, 0,
    "The misaligned kernel accesses that were emulated");

/*
 * The attribute test of the fixup reads the upper nibble of the attribute
 * byte: 0000 is Device memory of any kind, anything else is Normal.  The
 * attributes FreeBSD installs must agree: the Device ones are Device, the
 * Normal ones are not.
 */
CTASSERT((MAIR_DEVICE_nGnRE & AF_MAIR_DEVICE_TYPE_MASK) == 0);
CTASSERT((MAIR_DEVICE_nGnRnE & AF_MAIR_DEVICE_TYPE_MASK) == 0);
CTASSERT((MAIR_NORMAL_NC & AF_MAIR_DEVICE_TYPE_MASK) != 0);
CTASSERT((MAIR_NORMAL_WB & AF_MAIR_DEVICE_TYPE_MASK) != 0);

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

int
arm64_kern_align_fixup(struct trapframe *frame, uint64_t far)
{
	struct af_fault f;
	uint32_t insn;
	u_int i;

	if (!arm64_align_fixup_active())
		return (0);
	if (!af_kern_pc_ok(frame->tf_elr, VM_MIN_KERNEL_ADDRESS))
		return (0);
	insn = *(uint32_t *)frame->tf_elr;

	for (i = 0; i < AF_REG_LR; i++)
		f.x[i] = frame->tf_x[i];
	f.x[AF_REG_LR] = frame->tf_lr;
	f.sp = frame->tf_sp;
	f.elr = frame->tf_elr;
	f.far = far;
	if (!af_fixup_fault(&f, insn, dczva_line_size, kern_align_isdev, NULL))
		return (0);
	for (i = 0; i < AF_REG_LR; i++)
		frame->tf_x[i] = f.x[i];
	frame->tf_lr = f.x[AF_REG_LR];
	frame->tf_sp = f.sp;
	frame->tf_elr = f.elr;

	atomic_add_64(&arm64_align_fixup_count, 1);
	return (1);
}
