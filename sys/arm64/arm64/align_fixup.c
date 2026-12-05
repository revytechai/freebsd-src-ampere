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
 * whose target is not Device memory (see align_fixup_subr.h).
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

#include "align_fixup_subr.h"

/*
 * The value table of the knob of the alignment fault fixup: one table per
 * knob, so that a knob that takes other words does not change what this
 * one takes.
 */
const struct platform_value platform_align_fixup_values[] = {
	PLATFORM_ALIGN_FIXUP_VALUES
};

/*
 * The value of the knob: "auto", "on" or "off".  The word is the value: a
 * number is never taken.  "auto" follows the platform.  It is read from
 * the fault path and written by a write of the knob, so it is read and
 * written atomically.
 */
static int arm64_align_fixup_setting = PQ_VALUE_AUTO;

/*
 * Is the fixup on?  Two questions, kept apart:
 *
 *  - Is it required?  Where the quirk of the platform is in effect, or
 *    where the forced device mappings are in effect: a mapping of Device
 *    memory takes an alignment fault on an unaligned access, and the
 *    kernel cannot emulate that for a program.  A required fixup is one
 *    that cannot be turned off.
 *  - Is it in effect?  Where it is required, or where the operator asked
 *    for it.  The fixup that is only asked for can be turned off again.
 *
 * The state is read without deciding: this is the fault path, and the
 * decision was made before any mapping that could fault here.
 */
int
arm64_align_fixup_active(void)
{

	return (platform_align_fixup_active_in(
	    atomic_load_int(&arm64_align_fixup_setting), platform_quirk_flags(),
	    platform_pcie_mappings_peek()));
}

/*
 * Is the fixup required?  Only what has been decided counts: before the
 * decision nothing is required, so that a loader tunable of "off" is
 * accepted at boot and overridden when the decision is made.  The
 * decision is never waited for here: a loader tunable is read long before
 * the arm64 nexus has reported anything about the ACPI tables.
 */
static int
arm64_align_fixup_required(void)
{

	return (platform_align_fixup_required_in(
	    platform_quirk_decided_flags(),
	    platform_pcie_mappings_active_from_decided_flags()));
}

/*
 * Why the fixup is required, as a phrase for the console: the platform
 * needs it, or the forced device mappings are in effect.  NULL when it is
 * not required.
 */
static const char *
arm64_align_fixup_required_reason(void)
{

	if ((platform_quirk_decided_flags() & PQ_ALIGN_FIXUP) != 0)
		return ("this platform needs the alignment fault fixup");
	if (platform_pcie_mappings_active_from_decided_flags())
		return ("the forced device mappings are in effect");
	return (NULL);
}

/*
 * The word of the setting in effect.  It is the value the knob was set
 * to; the state in effect is arm64_align_fixup_active().  A setting of
 * "off" that the platform refuses is shown as "auto": the platform
 * decides then, and the operator's word had no effect.
 */
static const char *
arm64_align_fixup_setting_name(void)
{
	const char *name;

	if (atomic_load_int(&arm64_align_fixup_setting) == PQ_VALUE_OFF &&
	    arm64_align_fixup_active())
		return ("auto");
	name = platform_value_name(platform_align_fixup_values,
	    atomic_load_int(&arm64_align_fixup_setting));
	return (name != NULL ? name : "auto");
}

/*
 * The knob of the alignment fault fixup: what it is called, and the words
 * it takes.
 */
static struct platform_knob platform_align_fixup_knob = {
	.name = "machdep.align_fixup",
	.values_name = "machdep.align_fixup_values",
	.values = platform_align_fixup_values,
};

/*
 * A write of the knob: a word of the value table, or EINVAL.  While the
 * fixup is required, "off" is EBUSY and nothing changes: an unaligned
 * access to Device memory would panic the kernel.
 */
static int
arm64_align_fixup_write(int setting)
{

	if (setting == PQ_VALUE_OFF && arm64_align_fixup_required())
		return (EBUSY);
	atomic_store_int(&arm64_align_fixup_setting, setting);
	return (0);
}

static int
arm64_align_fixup_sysctl(SYSCTL_HANDLER_ARGS)
{
	struct platform_knob_words w;
	char buf[32];
	const char *reason;
	int error, setting;

	if (req->newptr != NULL) {
		/* The loader tunable, at boot. */
		error = platform_knob_word(oidp, arg1, arg2, req,
		    &platform_align_fixup_knob, &w, &setting);
		if (error != 0)
			return (error);
		error = arm64_align_fixup_write(setting);
		if (error == EBUSY) {
			reason = arm64_align_fixup_required_reason();
			printf("machdep.align_fixup: cannot be turned off: %s; "
			    "an unaligned access to Device memory would panic "
			    "the kernel; leave the fixup on, or set "
			    "machdep.align_fixup=\"auto\" or \"on\" in "
			    "/boot/loader.conf and reboot\n",
			    reason != NULL ? reason : "the fixup is required");
		}
		return (error);
	}
	/* The setting in effect. */
	strlcpy(buf, arm64_align_fixup_setting_name(), sizeof(buf));
	return (sysctl_handle_string(oidp, buf, 0, req));
}
SYSCTL_PROC(_machdep, OID_AUTO, align_fixup,
    CTLTYPE_STRING | CTLFLAG_RWTUN | CTLFLAG_MPSAFE, NULL, 0,
    arm64_align_fixup_sysctl, "A",
    "The alignment fault fixup: auto, on or off; off is refused while the "
    "fixup is required");

static int
arm64_align_fixup_values_sysctl(SYSCTL_HANDLER_ARGS)
{
	char buf[64];

	platform_value_list(platform_align_fixup_values, buf, sizeof(buf));
	return (sysctl_handle_string(oidp, buf, 0, req));
}
SYSCTL_PROC(_machdep, OID_AUTO, align_fixup_values,
    CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_MPSAFE, NULL, 0,
    arm64_align_fixup_values_sysctl, "A",
    "The accepted values of the alignment fault fixup");

static int
arm64_align_fixup_active_sysctl(SYSCTL_HANDLER_ARGS)
{
	char buf[32];

	/* A word, not a number: on or off. */
	strlcpy(buf, platform_active_word(platform_align_fixup_values,
	    arm64_align_fixup_active()), sizeof(buf));
	return (sysctl_handle_string(oidp, buf, 0, req));
}
SYSCTL_PROC(_machdep, OID_AUTO, align_fixup_active,
    CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_MPSAFE, NULL, 0,
    arm64_align_fixup_active_sysctl, "A",
    "Whether the alignment fault fixup is on: on or off");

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
 * A loader tunable that is read before the decision is made, and that
 * the platform does not allow, is said on the console and not silent.
 * The decision is made by now: the arm64 nexus has reported, or the last
 * system initialization has said that it will not.
 */
static void
arm64_align_fixup_check(void *arg __unused)
{
	const char *reason;

	if (atomic_load_int(&arm64_align_fixup_setting) != PQ_VALUE_OFF)
		return;
	reason = arm64_align_fixup_required_reason();
	if (reason == NULL)
		return;
	printf("machdep.align_fixup: \"off\" is refused: %s; an unaligned "
	    "access to Device memory would panic the kernel; set "
	    "machdep.align_fixup=\"auto\" or \"on\" in /boot/loader.conf and "
	    "reboot\n", reason);
}
SYSINIT(arm64_align_fixup_check, SI_SUB_LAST, SI_ORDER_LAST,
    arm64_align_fixup_check, NULL);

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
