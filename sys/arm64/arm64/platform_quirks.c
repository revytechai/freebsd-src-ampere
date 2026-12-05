/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The platform quirk registry of arm64: the decision, once, of which
 * quirks of the platform the kernel is running on are in effect, and the
 * sysctls that show it.  The registry itself, the matcher and the rules
 * are in <sys/platform_quirks.h>.
 *
 * When it is decided.  The decision (the identity of the platform, the
 * quirks in effect and the reason) is made once, by the first caller that
 * asks for it, and before any device can map a PCIe BAR; the order of
 * events is in struct platform_quirks, which the tests use as well:
 *
 *  - On an ACPI boot the arm64 nexus tells us, from nexus_acpi_probe(),
 *    that the ACPI tables are usable (platform_quirks_acpi_tables()).  That
 *    runs when the root bus is configured, before the nexus children, and
 *    so before every PCI host bridge and every device below them attach.
 *    This is where the identity of the platform is read.  Nothing here can
 *    run earlier, because the tables do not exist earlier, and nothing
 *    that maps a BAR can run before it, because it has to attach below the
 *    nexus.  Until then an ACPI boot reads as "the safety quirks are in
 *    effect", the fail-safe answer.
 *  - Without ACPI (a device tree boot) there is no ACPI table and no
 *    ACPICA state: a SYSINIT before the root bus is configured decides,
 *    and does not call ACPICA.
 *  - If the nexus reports that the ACPI tables are not usable, or never
 *    reports (the last SYSINIT says so), an ACPI boot cannot be told
 *    apart from a platform that needs the safety quirks: it fails safe,
 *    with them in effect, and does not call ACPICA.
 */

#include "opt_acpi.h"
#include "opt_platform.h"

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/sysctl.h>
#include <sys/platform_quirks.h>

#include <machine/atomic.h>
#include <machine/machdep.h>
#include <machine/md_var.h>

#ifdef DEV_ACPI
#include <contrib/dev/acpica/include/acpi.h>
#endif
#ifdef FDT
#include <dev/ofw/openfirm.h>
#endif

/* ACPICA table instances count from one. */
#define	PQ_ACPI_TABLE_FIRST_INSTANCE	1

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
 * Is this an ACPI boot?  The bus method is set in initarm(), long before
 * anything here runs.
 */
static int
platform_op_bus_is_acpi(void *arg __unused)
{

	return (arm64_bus_method == ARM64_BUS_ACPI);
}

/*
 * The identity of the platform.
 *
 * On an ACPI boot it is the header of the MCFG table: the table that says
 * where the PCIe configuration space is.  Only called when the nexus has
 * said that the ACPI tables are usable: on a device tree boot ACPICA was
 * never initialised and is not called.  AcpiGetTableHeader() copies the
 * header out of the root table list and takes no table reference, so there
 * is nothing to put back.
 *
 * On a boot without ACPI it is the "compatible" property of the root node
 * of the device tree.
 */
static int
platform_op_lookup(void *arg __unused, struct platform_identity *id)
{

#ifdef DEV_ACPI
	if (arm64_bus_method == ARM64_BUS_ACPI) {
		ACPI_TABLE_HEADER hdr;
		ACPI_STATUS status;

		status = AcpiGetTableHeader(ACPI_SIG_MCFG,
		    PQ_ACPI_TABLE_FIRST_INSTANCE, &hdr);
		if (status == AE_NOT_FOUND) {
			printf("platform: no ACPI MCFG table: the platform "
			    "cannot be identified; check the firmware\n");
			return (PQ_LOOKUP_ABSENT);
		}
		if (ACPI_FAILURE(status)) {
			/*
			 * The diagnosis; the line at boot says what is
			 * done about it.
			 */
			printf("platform: the ACPI MCFG table could not be "
			    "read (%s); check the firmware\n",
			    AcpiFormatException(status));
			return (PQ_LOOKUP_FAILED);
		}
		memcpy(id->match.signature, hdr.Signature,
		    PLATFORM_SIGNATURE_SIZE);
		memcpy(id->match.oem_id, hdr.OemId, PLATFORM_OEM_ID_SIZE);
		memcpy(id->match.oem_table_id, hdr.OemTableId,
		    PLATFORM_OEM_TABLE_ID_SIZE);
		id->match.oem_revision = hdr.OemRevision;
		id->match.kind = PMK_ACPI_OEM;
		return (PQ_LOOKUP_FOUND);
	}
#endif
#ifdef FDT
	{
		phandle_t root;
		ssize_t len;

		root = OF_peer(0);
		if (root == 0) {
			/*
			 * There is no device tree: the platform cannot be
			 * told apart, so the decision fails safe.
			 */
			return (PQ_LOOKUP_FAILED);
		}
		len = OF_getprop(root, "compatible", id->match.compatible,
		    sizeof(id->match.compatible) - 1);
		if (len < 0)
			/* No such property: there is no identity to match. */
			return (PQ_LOOKUP_ABSENT);
		if (len >= (ssize_t)sizeof(id->match.compatible)) {
			/*
			 * A property that does not fit cannot be read to
			 * the end: the identity is unknown, not the
			 * identity of another machine.
			 */
			return (PQ_LOOKUP_FAILED);
		}
		id->match.compatible[len] = '\0';
		id->compatible_len = len;
		id->match.kind = PMK_FDT_COMPAT;
		return (PQ_LOOKUP_FOUND);
	}
#endif
	return (PQ_LOOKUP_ABSENT);
}

static void platform_op_announce(void *arg __unused, const char *msg);
static void platform_op_published(void *arg __unused);

static const struct platform_quirks_ops platform_quirks_ops = {
	.bus_is_acpi = platform_op_bus_is_acpi,
	.lookup = platform_op_lookup,
	.announce = platform_op_announce,
	.published = platform_op_published,
};
static struct platform_quirks platform_quirks_state = {
	.ops = &platform_quirks_ops,
};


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
 * The word of a knob, from a request: the value of the word, and the word
 * itself.  A word that is not in the table is said on the console, with
 * the words that are accepted, and EINVAL is returned: an error that says
 * nothing of the kind leaves the reader guessing.
 */
int
platform_knob_word(SYSCTL_HANDLER_ARGS, const struct platform_knob *k,
    struct platform_knob_words *w, int *value)
{
	const struct platform_value *tab = k->values;
	int known;
	size_t len, n;

	len = req->newlen - req->newidx;
	if (len == 0) {
		platform_value_invalid(k->name, k->values_name, tab, "",
		    w->msg, sizeof(w->msg));
		printf("%s\n", w->msg);
		return (EINVAL);
	}
	if (len > sizeof(w->word) - 1) {
		/*
		 * The word is too long to be a word: say as much of it as
		 * fits, so that the reader knows which value was refused.
		 */
		n = sizeof(w->word) - 1;
		if (SYSCTL_IN(req, w->word, n) != 0)
			return (EINVAL);
		w->word[n] = '\0';
		platform_value_too_long(k->name, k->values_name, tab, w->word,
		    w->msg, sizeof(w->msg));
		printf("%s\n", w->msg);
		return (EINVAL);
	}
	/*
	 * The word is copied in with the sysctl machinery: at run time the
	 * request carries a user address, and reading it directly would
	 * take a fault in kernel mode.
	 */
	if (SYSCTL_IN(req, w->word, len) != 0)
		return (EINVAL);
	w->word[len] = '\0';
	if (!platform_word_is_clean(w->word, len)) {
		/*
		 * A NUL inside the write: it is not a word, and nothing
		 * after the NUL may be ignored.
		 */
		platform_value_invalid(k->name, k->values_name, tab, w->word,
		    w->msg, sizeof(w->msg));
		printf("%s\n", w->msg);
		return (EINVAL);
	}
	*value = platform_value_setting(tab, w->word, &known);
	if (!known) {
		platform_value_invalid(k->name, k->values_name, tab, w->word,
		    w->msg, sizeof(w->msg));
		printf("%s\n", w->msg);
		return (EINVAL);
	}
	return (0);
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
 * The arm64 nexus calls this once the ACPI tables are usable (or known not
 * to be), before any device below it attaches.  The first report counts.
 */
void
platform_quirks_acpi_tables(int usable)
{

	platform_quirks_report(&platform_quirks_state, usable);
}

/*
 * Without ACPI, decide at SI_ORDER_SECOND of SI_SUB_CONFIGURE, which runs
 * before the root bus is configured (configure2 is SI_ORDER_THIRD in
 * autoconf.c), so that the decision precedes every device attach.  An ACPI
 * boot is not decided here, it waits for the nexus.
 */
static void
platform_quirks_early(void *arg __unused)
{

	if (arm64_bus_method == ARM64_BUS_FDT)
		platform_quirks_ensure(&platform_quirks_state);
}
SYSINIT(platform_quirks_early, SI_SUB_CONFIGURE, SI_ORDER_SECOND,
    platform_quirks_early, NULL);

/*
 * A safety net, not the mechanism: if nothing has reported by the time
 * the system is up, there are no usable ACPI tables.
 */
static void
platform_quirks_last(void *arg __unused)
{

	platform_quirks_acpi_tables(0);
}
SYSINIT(platform_quirks_last, SI_SUB_LAST, SI_ORDER_ANY, platform_quirks_last,
    NULL);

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

/* The reason of the decision, as a word. */
const char *
platform_quirk_reason(void)
{

	if (!platform_quirks_is_decided(&platform_quirks_state))
		return (platform_reason_word(PQ_REASON_UNDECIDED));
	return (platform_reason_word_for(platform_quirks_state.reason,
	    platform_quirks_state.early));
}

/*
 * A read-only string sysctl whose value is computed when it is read: the
 * value is copied into the buffer of the caller, which is where it comes
 * from.
 */
static int
platform_string_sysctl(SYSCTL_HANDLER_ARGS, const char *value)
{
	size_t len;

	len = strlen(value) + 1;
	return (SYSCTL_OUT(req, __DECONST(char *, value), len));
}

SYSCTL_NODE(_hw, OID_AUTO, platform, CTLFLAG_RD | CTLFLAG_MPSAFE, NULL,
    "The platform the kernel is running on");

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
