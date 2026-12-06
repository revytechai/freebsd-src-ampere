/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The platform quirk registry: the decision, once, of which quirks of the
 * platform the kernel is running on are in effect, and the sysctls that
 * show it.  The identities and the rows are those that the files of the
 * platforms registered, in <dev/platform_quirks/pq_registry.h>; the
 * matcher and the rules are in the headers of this directory, so that
 * they can be tested from userland.  What depends on the architecture (how
 * the machine was booted, when the decision starts) is supplied by the
 * architecture, and the order of events is in struct platform_quirks.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/sysctl.h>
#include <sys/platform_quirks.h>
#include <dev/platform_quirks/pq_words.h>

static int
platform_op_bus_is_acpi(void *arg __unused)
{

	return (platform_quirks_md_bus_is_acpi());
}

/*
 * The identity of the platform: from the ACPI tables on an ACPI boot, from
 * the device tree without ACPI.  The decision only asks for it when it
 * may: on an ACPI boot when the nexus has said that the tables are usable,
 * and ACPICA is never called on a boot without ACPI.
 */
static int
platform_op_lookup(void *arg, struct platform_identity *id)
{

	if (platform_op_bus_is_acpi(arg))
		return (platform_identity_acpi(id));
	return (platform_identity_fdt(id));
}

static void platform_op_announce(void *arg __unused, const char *msg);
static void platform_op_published(void *arg __unused);

static const struct platform_quirks_ops platform_quirks_ops = {
	.bus_is_acpi = platform_op_bus_is_acpi,
	.lookup = platform_op_lookup,
	.announce = platform_op_announce,
	.published = platform_op_published,
};
struct platform_quirks platform_quirks_state = {
	.ops = &platform_quirks_ops,
};

static void
platform_op_announce(void *arg __unused, const char *msg)
{

	printf("%s", msg);
}

/*
 * The decision has been published: say what it is.  The line is only
 * printed when there is something to say: a platform that was read and
 * matched nothing says nothing.
 */
static void
platform_op_published(void *arg __unused)
{
	char buf[512];
	const char *msg;

	msg = platform_quirks_boot_message(platform_quirks_state.reason,
	    platform_quirks_state.name, platform_quirks_state.flags,
	    platform_quirks_state.reference, platform_quirks_state.near_name,
	    platform_quirks_state.early, buf, sizeof(buf));
	if (msg != NULL) {
		strlcat(buf, "\n", sizeof(buf));
		platform_quirks_ops.announce(platform_quirks_ops.arg, buf);
	}
}

/*
 * The nexus (through the architecture) says whether the ACPI tables are
 * usable.  The first report counts.
 */
void
platform_quirks_acpi_report(int usable)
{

	platform_quirks_report(&platform_quirks_state, usable);
}

/* Decide, if nobody has and it can be done now. */
void
platform_quirks_decide_now(void)
{

	platform_quirks_ensure(&platform_quirks_state);
}

/*
 * Is the quirk in effect?  Decides first if nobody has, and waits for the
 * decision if somebody else is making it.
 */
int
platform_quirk_enabled(unsigned int quirk)
{

	return ((platform_quirks_get_flags(&platform_quirks_state) & quirk) !=
	    0);
}

/*
 * Is the quirk in effect?  Without deciding: this is the fault path, and
 * the decision was made before any mapping that could fault here.
 */
int
platform_quirk_peek_enabled(unsigned int quirk)
{

	return ((platform_quirks_peek_flags(&platform_quirks_state) & quirk) !=
	    0);
}

/* The quirks in effect, without deciding. */
unsigned int
platform_quirk_flags(void)
{

	return (platform_quirks_peek_flags(&platform_quirks_state));
}

/* The quirks that have been decided, without deciding. */
unsigned int
platform_quirk_decided_flags(void)
{

	return (platform_quirks_decided_flags(&platform_quirks_state));
}

/* The name of the platform, or NULL when there is none. */
const char *
platform_quirk_platform_name(void)
{

	if (!platform_quirks_is_decided(&platform_quirks_state))
		return (NULL);
	return (platform_quirks_state.name);
}

/* The reference of the platform, or NULL when there is none. */
const char *
platform_quirk_reference(void)
{

	if (!platform_quirks_is_decided(&platform_quirks_state))
		return (NULL);
	return (platform_quirks_state.reference);
}

/* The reason of the decision, as a word. */
const char *
platform_quirk_reason(void)
{

	if (!platform_quirks_is_decided(&platform_quirks_state))
		return (platform_reason_word(PQ_REASON_UNDECIDED));
	return (platform_reason_word_for(platform_quirks_state.reason,
	    platform_quirks_state.early));
}

static int
platform_name_sysctl(SYSCTL_HANDLER_ARGS)
{
	const char *name;

	name = platform_quirk_platform_name();
	if (name == NULL) {
		/*
		 * Before the decision there is no platform; after it, there
		 * is one that no row of the registry matched.
		 */
		name = platform_quirks_is_decided(&platform_quirks_state) ?
		    "" : "undecided";
	}
	return (platform_string_sysctl(oidp, arg1, arg2, req, name));
}

static int
platform_quirks_sysctl(SYSCTL_HANDLER_ARGS)
{
	char buf[256];

	/*
	 * What has been decided: before the decision there is no platform
	 * and no quirk, and the reason says that.
	 */
	platform_quirks_flags_value(
	    platform_quirks_decided_flags(&platform_quirks_state),
	    platform_quirks_is_decided(&platform_quirks_state), buf,
	    sizeof(buf));
	return (platform_string_sysctl(oidp, arg1, arg2, req, buf));
}

static int
platform_reason_sysctl(SYSCTL_HANDLER_ARGS)
{

	return (platform_string_sysctl(oidp, arg1, arg2, req,
	    platform_quirk_reason()));
}

SYSCTL_NODE(_hw, OID_AUTO, platform, CTLFLAG_RD | CTLFLAG_MPSAFE, NULL,
    "The platform the kernel is running on");

SYSCTL_PROC(_hw_platform, OID_AUTO, name, CTLTYPE_STRING | CTLFLAG_RD |
    CTLFLAG_MPSAFE, NULL, 0, platform_name_sysctl, "A",
    "The name of the platform the kernel is running on: undecided before "
    "the decision is made, empty when no platform matched");
SYSCTL_PROC(_hw_platform, OID_AUTO, quirks, CTLTYPE_STRING | CTLFLAG_RD |
    CTLFLAG_MPSAFE, NULL, 0, platform_quirks_sysctl, "A",
    "The names of the quirks of the platform that are in effect, space "
    "separated: undecided before the decision is made, none when no "
    "quirk is in effect");
SYSCTL_PROC(_hw_platform, OID_AUTO, reason, CTLTYPE_STRING | CTLFLAG_RD |
    CTLFLAG_MPSAFE, NULL, 0, platform_reason_sysctl, "A",
    "Why the quirks of the platform are what they are: matched, not "
    "matched, tables unreadable (fail safe), identity table absent (fail "
    "safe), no ACPI (device tree) or not yet decided; matched and not "
    "matched are followed by \"(provisional answer kept)\" when a fix asked "
    "before the platform was known");
