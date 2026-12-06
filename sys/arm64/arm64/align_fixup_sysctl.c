/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The knob of the alignment fault fixup (machdep.align_fixup and its
 * companions): the words it takes, the state that is asked of it, and the
 * check that says on the console when the platform refuses "off".  The
 * fixup itself is in align_fixup.c.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/sysctl.h>
#include <sys/platform_quirks.h>

#include <machine/atomic.h>
#include <machine/md_var.h>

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
