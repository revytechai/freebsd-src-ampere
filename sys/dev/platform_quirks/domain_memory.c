/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The memory domain of the platform quirks: the knob of the forced device
 * mappings (hw.platform.pcie_mappings and its companions), the state that
 * the linuxkpi mappings ask, the check that says on the console when the
 * platform refuses "off", and the device windows of the platform.  The
 * alignment fault fixup, the other consumer of the domain, has its own
 * knob in sys/arm64/arm64/align_fixup_sysctl.c.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/sysctl.h>
#include <sys/platform_quirks.h>

#include <machine/atomic.h>

/*
 * The value table of the knob of the forced device mappings: one table
 * per knob, so that a knob that takes other words does not change what
 * this one takes.
 */
const struct platform_value platform_pcie_mappings_values[] = {
	PLATFORM_PCIE_MAPPINGS_VALUES
};

/*
 * The knob of the forced device mappings: "auto", "on" or "off".  The
 * word is the value: a number is never taken.  "auto" follows the
 * platform.
 */
static int platform_pcie_mappings_setting = PQ_VALUE_AUTO;

/*
 * The forced device mappings as they have been decided: before the
 * decision there are none, so that a loader tunable of "off" is accepted
 * at boot and overridden when the decision is made.
 */
int
platform_pcie_mappings_active_from_decided_flags(void)
{

	return (platform_pcie_mappings_active_in(
	    atomic_load_int(&platform_pcie_mappings_setting),
	    platform_quirk_decided_flags()));
}

/*
 * Are the device mappings of the platform forced?  The platform wins:
 * where the quirk is in effect, "off" is refused, because the quirk is
 * what keeps a fault from happening.
 *
 * The state of the registry is the decided one: the decision is made
 * before any device attaches, and a mapping that asks before the platform
 * is known takes the provisional answer, which is remembered, so that the
 * state does not change under a driver that has already mapped.
 */
int
platform_pcie_mappings_active(void)
{

	return (platform_pcie_mappings_active_of(&platform_quirks_state,
	    platform_pcie_mappings_setting));
}

/*
 * The same question without deciding: the fault path, which must not
 * wait, and the state before the decision is made.
 */
int
platform_pcie_mappings_peek(void)
{

	return (platform_pcie_mappings_peek_of(&platform_quirks_state,
	    platform_pcie_mappings_setting));
}


/*
 * A loader tunable that is read before the decision is made, and that
 * the platform does not allow, is said on the console and not silent.
 */
static void
platform_pcie_mappings_check(void *arg __unused)
{

	if (!platform_knob_off_refused(
	    atomic_load_int(&platform_pcie_mappings_setting),
	    platform_quirk_decided_flags(), PQ_PCIE_DEVICE_MAPPINGS))
		return;
	printf("hw.platform.pcie_mappings: \"off\" is refused: this platform "
	    "needs the forced device mappings; set "
	    "hw.platform.pcie_mappings=\"auto\" or \"on\" in "
	    "/boot/loader.conf and reboot; see platform_quirks(4)\n");
}
SYSINIT(platform_pcie_mappings_check, SI_SUB_LAST, SI_ORDER_LAST,
    platform_pcie_mappings_check, NULL);

/*
 * The device windows of the platform, without deciding and without
 * waiting: NULL stands for every range that is not RAM.  Safe from the
 * fault path.
 */
const struct platform_window *
platform_quirk_device_windows(size_t *count)
{

	return (platform_quirks_peek_windows(&platform_quirks_state, count));
}

/*
 * The knob of the forced device mappings: what it is called, and the
 * words it takes.
 */
static struct platform_knob platform_pcie_mappings_knob = {
	.name = "hw.platform.pcie_mappings",
	.values_name = "hw.platform.pcie_mappings_values",
	.values = platform_pcie_mappings_values,
};

/*
 * The knob of the forced device mappings: a word of the value table, or
 * EINVAL.  The setting is read once, at boot, from the loader tunable of
 * the same name; it cannot be changed while the system runs, because the
 * mappings that were made keep the attribute they have.
 */
static int
platform_pcie_mappings_sysctl(SYSCTL_HANDLER_ARGS)
{
	struct platform_knob_words w;
	char buf[32];
	const char *name;
	int error, setting;

	if (req->newptr != NULL) {
		/* The loader tunable, at boot. */
		error = platform_knob_word(oidp, arg1, arg2, req,
		    &platform_pcie_mappings_knob, &w, &setting);
		if (error != 0)
			return (error);
		atomic_store_int(&platform_pcie_mappings_setting, setting);
		return (0);
	}
	/*
	 * The setting in effect.  A setting of "off" that the platform
	 * refuses is shown as "auto": the platform decides then, and the
	 * operator's word had no effect.  A read must not decide or latch
	 * the provisional answer, so it only peeks.
	 */
	name = platform_value_name(platform_pcie_mappings_values,
	    atomic_load_int(&platform_pcie_mappings_setting));
	if (name == NULL)
		name = "auto";
	if (atomic_load_int(&platform_pcie_mappings_setting) == PQ_VALUE_OFF &&
	    platform_pcie_mappings_peek())
		name = "auto";
	strlcpy(buf, name, sizeof(buf));
	return (platform_string_sysctl(oidp, arg1, arg2, req, buf));
}
SYSCTL_PROC(_hw_platform, OID_AUTO, pcie_mappings,
    CTLTYPE_STRING | CTLFLAG_RDTUN | CTLFLAG_MPSAFE, NULL, 0,
    platform_pcie_mappings_sysctl, "A",
    "The forced device mappings of the platform: auto, on or off; read-only "
    "at run time, set in /boot/loader.conf and reboot; off is refused "
    "where the platform needs them");

static int
platform_pcie_mappings_values_sysctl(SYSCTL_HANDLER_ARGS)
{
	char buf[64];

	platform_value_list(platform_pcie_mappings_values, buf, sizeof(buf));
	return (platform_string_sysctl(oidp, arg1, arg2, req, buf));
}
SYSCTL_PROC(_hw_platform, OID_AUTO, pcie_mappings_values,
    CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_MPSAFE, NULL, 0,
    platform_pcie_mappings_values_sysctl, "A",
    "The accepted values of the forced device mappings");

static int
platform_pcie_mappings_active_sysctl(SYSCTL_HANDLER_ARGS)
{
	char buf[32];

	/*
	 * A read must not decide or latch the provisional answer.  The
	 * answer is a word, not a number: on or off.
	 */
	strlcpy(buf, platform_active_word(platform_pcie_mappings_values,
	    platform_pcie_mappings_peek()), sizeof(buf));
	return (platform_string_sysctl(oidp, arg1, arg2, req, buf));
}
SYSCTL_PROC(_hw_platform, OID_AUTO, pcie_mappings_active,
    CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_MPSAFE, NULL, 0,
    platform_pcie_mappings_active_sysctl, "A",
    "Whether the device mappings of the platform are forced: on or off");
