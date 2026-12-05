/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The platform quirk registry.
 *
 * A platform can need the kernel to do something other than what it does
 * everywhere else: read the PCIe configuration space in another width,
 * map the device windows with another memory attribute, emulate the
 * alignment faults that its memory takes.  Such a platform is a row of
 * the registry: how it is recognised, what it is called, the quirks it
 * needs, and the reference that says so.
 *
 * The registry is generic.  A fix asks for a quirk by name and never for
 * a platform, so that a correction on another system is one more row and
 * no change to the fix.
 *
 * The decision, once.
 *
 *  - The platform is recognised before any device below the root bus
 *    attaches: on an ACPI boot when the arm64 nexus reports that the
 *    ACPI tables are usable, and on a boot without ACPI (a device tree
 *    boot) by a SYSINIT before the root bus is configured.  ACPICA is
 *    never called on a boot without ACPI.
 *  - The decision is made once.  The first caller that needs the answer
 *    makes it; every other caller waits for it, so that two CPUs cannot
 *    decide twice, or see half of a decision.
 *  - A platform that cannot be told apart is not a platform that needs
 *    nothing: when the tables exist but cannot be read, the decision
 *    fails safe and the safety quirks are in effect.  The reason says so.
 *
 * The matcher, the table and the rules are pure functions, so that they
 * can be tested from userland.
 */

#ifndef	_SYS_PLATFORM_QUIRKS_H_
#define	_SYS_PLATFORM_QUIRKS_H_

#include <sys/types.h>
#include <sys/errno.h>
#include <sys/sysctl.h>
#ifdef	_KERNEL
#include <sys/libkern.h>
#include <sys/systm.h>
#else
#include <string.h>
#include <strings.h>
#endif

/*
 * The quirks of a platform.  Each one is a named bit, and each has a
 * name: the sysctls and the boot line show the names, never the numbers.
 */
enum platform_quirk {
	PQ_QUIRK_NONE			= 0,
	/*
	 * The PCIe configuration space is read as aligned 32-bit reads of
	 * the ECAM window, and the bytes that are wanted are taken out of
	 * the dword by hand.  A platform whose narrow reads return wrong
	 * data needs this: a device behind a PCIe switch then reads as
	 * device 0, class 0, and is never attached.
	 */
	PQ_PCIE_ECAM_32BIT_READS	= 1 << 0,
	/*
	 * The device mappings of the platform are forced: an uncacheable
	 * or write-combining kernel mapping of a PCIe window is
	 * Device-nGnRE.  A write with discontiguous byte enables to a
	 * Normal mapping can go to the wrong address on such a platform.
	 */
	PQ_PCIE_DEVICE_MAPPINGS	= 1 << 1,
	/*
	 * The kernel emulates the alignment faults that the platform takes
	 * on Device memory: an unaligned access to Device memory faults on
	 * every implementation, and the fixup splits the access into
	 * naturally aligned pieces.
	 */
	PQ_ALIGN_FIXUP		= 1 << 2
};

/*
 * The name of each quirk.  One table, so that the sysctls, the boot line
 * and the tests cannot disagree about what a quirk is called.
 */
struct platform_quirk_name {
	unsigned int	quirk;
	const char	*name;
};

#define	PLATFORM_QUIRK_NAME_TABLE					\
	{ PQ_PCIE_ECAM_32BIT_READS, "pcie_ecam_32bit_reads" },		\
	{ PQ_PCIE_DEVICE_MAPPINGS, "pcie_device_mappings" },		\
	{ PQ_ALIGN_FIXUP, "align_fixup" }

/* The table of the names of the quirks. */
static __inline const struct platform_quirk_name *
platform_quirk_name_table(size_t *count)
{
	static const struct platform_quirk_name names[] = {
		PLATFORM_QUIRK_NAME_TABLE
	};

	if (count != NULL)
		*count = sizeof(names) / sizeof(names[0]);
	return (names);
}

/* The name of a quirk, or NULL when the bit is not one of ours. */
static __inline const char *
platform_quirk_name(unsigned int quirk)
{
	const struct platform_quirk_name *names;
	size_t count, i;

	names = platform_quirk_name_table(&count);
	for (i = 0; i < count; i++)
		if (names[i].quirk == quirk)
			return (names[i].name);
	return (NULL);
}

/*
 * The names of the quirks in a mask, space separated, for the sysctl and
 * for the boot line.  An empty mask gives an empty string.
 */
static __inline void
platform_quirk_flags_format(unsigned int flags, char *buf, size_t buflen)
{
	const struct platform_quirk_name *names;
	size_t count, i;

	if (buflen == 0)
		return;
	buf[0] = '\0';
	names = platform_quirk_name_table(&count);
	for (i = 0; i < count; i++) {
		if ((flags & names[i].quirk) == 0)
			continue;
		if (buf[0] != '\0')
			strlcat(buf, " ", buflen);
		strlcat(buf, names[i].name, buflen);
	}
}

/*
 * The value of the sysctl that shows the quirks: the names of the
 * quirks that are in effect, or "none" when the decision is made and no
 * quirk is in effect.  Before the decision there is nothing to show.
 */
static __inline void
platform_quirks_flags_value(unsigned int flags, int decided, char *buf,
    size_t buflen)
{

	if (buflen == 0)
		return;
	if (!decided) {
		strlcpy(buf, "undecided", buflen);
		return;
	}
	platform_quirk_flags_format(flags, buf, buflen);
	if (buf[0] == '\0')
		strlcpy(buf, "none", buflen);
}

/*
 * The quirks that are safety quirks.  A platform that cannot be told
 * apart is treated as needing all of them, because each of them keeps a
 * fault from happening.  The 32-bit ECAM configuration reads are not one
 * of them: they cost a device behind a switch, not a fault.
 */
#define	PQ_SAFETY_FLAGS	(PQ_PCIE_DEVICE_MAPPINGS | PQ_ALIGN_FIXUP)

/*
 * The width of the fields of an ACPI table header, in bytes.  The
 * signature is four bytes, the OEM id six and the table id eight; the
 * last two are space padded.
 */
#define	PLATFORM_SIGNATURE_SIZE	4
#define	PLATFORM_OEM_ID_SIZE		6
#define	PLATFORM_OEM_TABLE_ID_SIZE	8

/* The size of the strings of a SMBIOS identity and of a device tree. */
#define	PLATFORM_SMBIOS_STRING_SIZE	64
#define	PLATFORM_FDT_COMPAT_SIZE	128

/*
 * Where the identity of a platform comes from.  The fields of the kind
 * that is used are the ones that are compared; the fields of the other
 * kinds are not.
 */
enum platform_match_kind {
	PMK_NONE = 0,
	/* The OEM fields of an ACPI table, e.g. the MCFG table. */
	PMK_ACPI_OEM,
	/* The system information of the SMBIOS tables. */
	PMK_SMBIOS,
	/* The "compatible" property of the root node of the device tree. */
	PMK_FDT_COMPAT
};

/*
 * How a row of the registry recognises its platform.
 */
struct platform_match {
	enum platform_match_kind	kind;
	/* PMK_ACPI_OEM: the header of the ACPI table. */
	char		signature[PLATFORM_SIGNATURE_SIZE + 1];
	char		oem_id[PLATFORM_OEM_ID_SIZE + 1];
	char		oem_table_id[PLATFORM_OEM_TABLE_ID_SIZE + 1];
	uint32_t	oem_revision;
	/* PMK_SMBIOS: the system manufacturer and product name. */
	char		smbios_manufacturer[PLATFORM_SMBIOS_STRING_SIZE];
	char		smbios_product[PLATFORM_SMBIOS_STRING_SIZE];
	/* PMK_FDT_COMPAT: the "compatible" property of the root node. */
	char		compatible[PLATFORM_FDT_COMPAT_SIZE];
};

/*
 * The identity of the platform the machine is, as its tables describe it:
 * the same fields a row is matched against, and the length of the
 * property they came from.
 */
struct platform_identity {
	struct platform_match	match;
	size_t			compatible_len;
};

/*
 * Does the ACPI table header match the row?  The fields are compared
 * over their full width: there is no prefix matching, so a variant of a
 * platform is not matched until it has been verified on hardware and
 * added to the registry.
 */
static __inline int
platform_match_acpi_oem(const struct platform_match *m, const char *signature,
    const char *oem_id, const char *oem_table_id, uint32_t oem_revision)
{

	if (memcmp(signature, m->signature, PLATFORM_SIGNATURE_SIZE) != 0)
		return (0);
	if (memcmp(oem_id, m->oem_id, PLATFORM_OEM_ID_SIZE) != 0)
		return (0);
	if (memcmp(oem_table_id, m->oem_table_id,
	    PLATFORM_OEM_TABLE_ID_SIZE) != 0)
		return (0);
	if (oem_revision != m->oem_revision)
		return (0);
	return (1);
}

/*
 * Does the SMBIOS system information match the row?  The manufacturer
 * and the product name are compared over their full width.
 */
static __inline int
platform_match_smbios(const struct platform_match *m,
    const char *manufacturer, const char *product)
{

	if (strcmp(manufacturer, m->smbios_manufacturer) != 0)
		return (0);
	if (strcmp(product, m->smbios_product) != 0)
		return (0);
	return (1);
}

/*
 * Does the "compatible" property of the device tree match the row?  The
 * property is a list of strings separated by NUL bytes; a row matches
 * when one of them is the string of the row, compared over its full
 * width.
 */
static __inline int
platform_match_fdt_compat(const struct platform_match *m, const char *property,
    size_t len)
{
	size_t i, plen, slen;

	slen = strlen(m->compatible);
	if (slen == 0)
		return (0);
	for (i = 0; i < len; i += plen + 1) {
		plen = strnlen(property + i, len - i);
		if (plen == slen && memcmp(property + i, m->compatible,
		    slen) == 0)
			return (1);
	}
	return (0);
}

/* Does the identity match the row? */
static __inline int
platform_identity_matches(const struct platform_match *m,
    const struct platform_identity *id)
{

	switch (m->kind) {
	case PMK_ACPI_OEM:
		if (id->match.kind != PMK_ACPI_OEM)
			return (0);
		return (platform_match_acpi_oem(m, id->match.signature,
		    id->match.oem_id, id->match.oem_table_id,
		    id->match.oem_revision));
	case PMK_SMBIOS:
		if (id->match.kind != PMK_SMBIOS)
			return (0);
		return (platform_match_smbios(m, id->match.smbios_manufacturer,
		    id->match.smbios_product));
	case PMK_FDT_COMPAT:
		if (id->match.kind != PMK_FDT_COMPAT)
			return (0);
		return (platform_match_fdt_compat(m, id->match.compatible,
		    id->compatible_len));
	default:
		return (0);
	}
}

/*
 * The vendor part of a "compatible" string: the text up to the first
 * comma, or all of it when there is none.
 */
static __inline size_t
platform_compat_vendor_len(const char *s)
{
	size_t i;

	for (i = 0; i < PLATFORM_FDT_COMPAT_SIZE && s[i] != '\0' &&
	    s[i] != ','; i++)
		continue;
	return (i);
}

/*
 * Is the identity of the same vendor as the row, whether or not the row
 * matches?  The kind of the two is the same, and for an ACPI table the OEM
 * id is equal over its full width, for the SMBIOS the manufacturer is
 * equal, and for a device tree the vendor part of the first "compatible"
 * string is equal.  It tells a platform that is a near miss of a row from
 * a platform the registry knows nothing about.
 */
static __inline int
platform_identity_same_vendor(const struct platform_match *row,
    const struct platform_identity *id)
{
	size_t len;

	if (row->kind != id->match.kind)
		return (0);
	switch (row->kind) {
	case PMK_ACPI_OEM:
		return (memcmp(row->oem_id, id->match.oem_id,
		    PLATFORM_OEM_ID_SIZE) == 0);
	case PMK_SMBIOS:
		return (strcmp(row->smbios_manufacturer,
		    id->match.smbios_manufacturer) == 0);
	case PMK_FDT_COMPAT:
		len = platform_compat_vendor_len(row->compatible);
		return (len != 0 && len == platform_compat_vendor_len(
		    id->match.compatible) && memcmp(row->compatible,
		    id->match.compatible, len) == 0);
	default:
		return (0);
	}
}

/*
 * One row of the registry: how the platform is recognised, what it is
 * called, the quirks it needs, and the reference that says so.
 */
struct platform_quirk_entry {
	struct platform_match	match;
	const char		*name;
	unsigned int		flags;
	const char		*reference;
};

/*
 * The bit that a fix gives to the platforms of the registry: one line per
 * fix, so that two fixes for one platform can be added without touching
 * the same lines.  A fix that is not there yet has no bit, and the
 * platform is then matched with no quirk in effect.
 */

/* The 32-bit ECAM configuration reads. */
#define	PQ_ALTRA_32BIT_READS	PQ_PCIE_ECAM_32BIT_READS

/* The forced device mappings. */
#define	PQ_ALTRA_MAPPINGS	0

/* The alignment fault fixup. */
#define	PQ_ALTRA_ALIGN_FIXUP	0

/*
 * The registry.  A platform may have one row with all of its quirks, or
 * one row per fix: the registry gives the union of the flags of the rows
 * that match.
 *
 * A row is matched over the full width of every field, and only then.  A
 * firmware that changes its MCFG OEM id, OEM table id or OEM revision is
 * a near miss: it is not matched, and it gets no quirk, until a row is
 * added for it after it has been verified on hardware.  The boot line
 * names the row it is a near miss of.  Every field of a row is spelled at
 * its full width (PLATFORM_SIGNATURE_SIZE, PLATFORM_OEM_ID_SIZE and
 * PLATFORM_OEM_TABLE_ID_SIZE, space padded as the table is): a shorter
 * field never matches.
 */
static __inline const struct platform_quirk_entry *
platform_quirk_table(size_t *count)
{
	static const struct platform_quirk_entry table[] = {
		{
			.match = {
				.kind = PMK_ACPI_OEM,
				.signature = "MCFG",
				.oem_id = "Ampere",
				.oem_table_id = "Altra   ",
				.oem_revision = 1,
			},
			.name = "Ampere Altra",
			.flags = PQ_ALTRA_32BIT_READS | PQ_ALTRA_MAPPINGS |
			    PQ_ALTRA_ALIGN_FIXUP,
			.reference = "Ampere Altra erratum 82288 (PCIE_65)",
		},
	};

	if (count != NULL)
		*count = sizeof(table) / sizeof(table[0]);
	return (table);
}

/*
 * What the registry found for a platform: the quirks in effect, and the
 * name and the reference of the platform.
 */
struct platform_quirk_result {
	unsigned int	flags;		/* the quirks in effect */
	int		matched;	/* 1 when a row matched */
	const char	*name;		/* the name of the platform, or NULL */
	const char	*reference;	/* the reference of the platform */
	/* A row of the same vendor that did not match, or NULL. */
	const char	*near_name;
};

/*
 * The quirks of the platform the identity describes, in the table given.
 * The flags of every row that matches are given; the name and the
 * reference are those of the first row that matches.  A platform that
 * matches no row has no quirk, and the name of the first row of the same
 * vendor, if there is one, so that a near miss can be told.
 */
static __inline void
platform_quirk_lookup_in(const struct platform_quirk_entry *table,
    size_t count, const struct platform_identity *id,
    struct platform_quirk_result *result)
{
	size_t i;

	result->flags = PQ_QUIRK_NONE;
	result->matched = 0;
	result->name = NULL;
	result->reference = NULL;
	result->near_name = NULL;
	for (i = 0; i < count; i++) {
		if (!platform_identity_matches(&table[i].match, id))
			continue;
		if (!result->matched) {
			result->matched = 1;
			result->name = table[i].name;
			result->reference = table[i].reference;
		}
		result->flags |= table[i].flags;
	}
	if (result->matched)
		return;
	for (i = 0; i < count; i++) {
		if (platform_identity_same_vendor(&table[i].match, id)) {
			result->near_name = table[i].name;
			return;
		}
	}
}

/* The quirks of the platform the identity describes, in the registry. */
static __inline void
platform_quirk_lookup(const struct platform_identity *id,
    struct platform_quirk_result *result)
{
	const struct platform_quirk_entry *table;
	size_t count;

	table = platform_quirk_table(&count);
	platform_quirk_lookup_in(table, count, id, result);
}

/*
 * What looking for the platform found.  A table that exists but could
 * not be read is not an answer: the decision fails safe, so that a
 * platform that cannot be told is never left without the safety quirks.
 * Not having ACPI at all (a device tree boot) has no table to look at
 * and is "absent".  An ACPI boot with no table cannot be told apart
 * either, and fails safe.
 */
enum platform_lookup {
	PQ_LOOKUP_ABSENT = 0,	/* no ACPI, or no table */
	PQ_LOOKUP_FAILED = 1,	/* the table could not be read */
	PQ_LOOKUP_FOUND = 2	/* the table was read */
};

/*
 * Why the decision came out as it did.  The word is what the sysctl
 * shows.
 */
enum platform_reason {
	PQ_REASON_MATCHED = 0,		/* a row of the registry matched */
	PQ_REASON_NOT_MATCHED = 1,	/* tables read, no row matched */
	PQ_REASON_UNREADABLE = 2,	/* tables unreadable: fail safe */
	PQ_REASON_NO_ACPI = 3,		/* no ACPI: a device tree boot */
	PQ_REASON_UNDECIDED = 4,	/* the decision is not made yet */
	PQ_REASON_ABSENT = 5		/* ACPI boot, no table: fail safe */
};

/*
 * The word of a reason.  Every reason has a word of its own, and a value
 * that is not a reason is said to be one that is unknown: a corrupted
 * reason must not read as "not matched".
 */
static __inline const char *
platform_reason_word(int reason)
{

	switch (reason) {
	case PQ_REASON_MATCHED:
		return ("matched");
	case PQ_REASON_NOT_MATCHED:
		return ("not matched");
	case PQ_REASON_UNREADABLE:
		return ("tables unreadable (fail safe)");
	case PQ_REASON_ABSENT:
		return ("identity table absent (fail safe)");
	case PQ_REASON_NO_ACPI:
		return ("no ACPI (device tree)");
	case PQ_REASON_UNDECIDED:
		return ("not yet decided");
	default:
		return ("unknown reason");
	}
}

/*
 * The word of a reason when a fix may have asked before the platform was
 * known ("early"): the answer that the fix was given is kept, and the
 * reason says so, so that the reason and the quirks in effect cannot
 * contradict each other.  The reasons that already fail safe, and the
 * reasons of a boot that cannot be early, are the plain words.
 */
static __inline const char *
platform_reason_word_for(int reason, int early)
{

	if (early) {
		if (reason == PQ_REASON_MATCHED)
			return ("matched (provisional answer kept)");
		if (reason == PQ_REASON_NOT_MATCHED)
			return ("not matched (provisional answer kept)");
	}
	return (platform_reason_word(reason));
}

/*
 * The line the kernel prints at boot, or NULL when there is nothing to
 * say.  A platform that was recognised says what it is and which quirks
 * are in effect; a platform whose tables could not be read says that the
 * quirks are in effect, to be safe, and where to look; a platform that
 * was read and matched nothing says nothing at all, unless it is a near
 * miss of a row of the registry ("near_name" is the name of that row): the
 * firmware may be a variant that has not been verified, and the line says
 * where to look.  A near miss is not matched, and has no quirk in effect:
 * see platform_quirk_lookup_in().  This is the line of the reason alone,
 * without the provisional answer.
 */
static __inline const char *
platform_quirks_boot_message_base(int reason, const char *name,
    unsigned int flags, const char *reference, const char *near_name,
    char *buf, size_t buflen)
{
	char names[256];

	if (buflen == 0)
		return (NULL);
	buf[0] = '\0';
	platform_quirk_flags_format(flags, names, sizeof(names));
	if (reason == PQ_REASON_MATCHED && name != NULL) {
		strlcat(buf, "platform: ", buflen);
		strlcat(buf, name, buflen);
		strlcat(buf, ": ", buflen);
		if (names[0] == '\0') {
			/*
			 * The row carries no quirk: the fix that the
			 * reference names is not in this kernel.
			 */
			strlcat(buf, "no quirk in effect; the fix for ",
			    buflen);
			if (reference != NULL)
				strlcat(buf, reference, buflen);
			else
				strlcat(buf, "this platform", buflen);
			strlcat(buf, " is not in this kernel", buflen);
			return (buf);
		}
		strlcat(buf, names, buflen);
		if (reference != NULL) {
			strlcat(buf, " (", buflen);
			strlcat(buf, reference, buflen);
			strlcat(buf, ")", buflen);
		}
		return (buf);
	}
	if (reason == PQ_REASON_UNREADABLE || reason == PQ_REASON_ABSENT) {
		strlcat(buf, "platform: unidentified: ", buflen);
		strlcat(buf, names, buflen);
		strlcat(buf, " in effect, to be safe; check the firmware "
		    "tables, and see platform_quirks(4)", buflen);
		return (buf);
	}
	if (reason == PQ_REASON_NOT_MATCHED && near_name != NULL) {
		strlcat(buf, "platform: firmware of ", buflen);
		strlcat(buf, near_name, buflen);
		strlcat(buf, " not in the registry: no quirk in effect; "
		    "check the firmware tables and hw.platform.reason, and see "
		    "platform_quirks(4)", buflen);
		return (buf);
	}
	return (NULL);
}

/*
 * Decide once.  The word that guards a decision is NEW (nobody has
 * started), BUSY (one caller is deciding) or DONE (the decision is
 * published), and may carry EARLY.  The caller that finds it NEW makes
 * the decision, which writes all of it (the flags, the name, the
 * reference and the reason), and only then publishes DONE with a release
 * store; every other caller waits for DONE, so that nobody can see part
 * of the decision.  A reader that sees DONE with an acquire load sees
 * all of it.  The decision must not ask for the decision itself, or it
 * would wait for itself.
 *
 * EARLY is set, with the same word, by a fix that had to be told the
 * provisional answer because the decision could not be made yet.  Setting
 * EARLY and starting the decision are both compare-and-swaps of this one
 * word, so either the decision starts after EARLY was set and sees it, or
 * it started first and the fix waits for the published decision instead
 * of taking the provisional answer.
 */
#define	PQ_BOOT_NEW		0
#define	PQ_BOOT_BUSY		1
#define	PQ_BOOT_DONE		2
#define	PQ_BOOT_EARLY		4

#ifdef	_KERNEL
#include <machine/cpu.h>
#define	PQ_SPINWAIT()	cpu_spinwait()
#else
#include <sched.h>
#define	PQ_SPINWAIT()	sched_yield()
#endif

/*
 * The line the kernel prints at boot, with the provisional answer.
 * "early" is set when a fix asked before the platform was known and was
 * given the provisional answer: the safety quirks are kept in effect, and
 * the line says so, whether or not a row matched, so that the quirks in
 * effect are never unexplained.
 */
static __inline const char *
platform_quirks_boot_message(int reason, const char *name,
    unsigned int flags, const char *reference, const char *near_name,
    int early, char *buf, size_t buflen)
{
	char safety[256];
	const char *msg;

	msg = platform_quirks_boot_message_base(reason, name, flags,
	    reference, near_name, buf, buflen);
	if (!early || (reason != PQ_REASON_MATCHED &&
	    reason != PQ_REASON_NOT_MATCHED) || buflen == 0)
		return (msg);
	platform_quirk_flags_format(flags & PQ_SAFETY_FLAGS, safety,
	    sizeof(safety));
	if (msg != NULL)
		strlcat(buf, "; ", buflen);
	else
		strlcpy(buf, "platform: ", buflen);
	strlcat(buf, "a fix asked before the platform was known: ", buflen);
	strlcat(buf, safety, buflen);
	strlcat(buf, " kept in effect (fail safe)", buflen);
	return (buf);
}

/*
 * What the arm64 nexus has said about the ACPI tables, and what follows
 * from it.  The decision can be made without ACPI at any time (there is
 * nothing to look at), and with ACPI only once the nexus has said
 * whether the tables are usable.  ACPICA may be called only on an ACPI
 * boot with usable tables: on a device tree boot it was never initialised.
 * An ACPI boot whose tables are not usable cannot be told apart from a
 * platform that needs the safety quirks, and fails safe.
 */
enum platform_acpi_report {
	PQ_ACPI_UNKNOWN = 0,	/* the nexus has not said yet */
	PQ_ACPI_TABLES = 1,	/* the ACPI tables are usable */
	PQ_ACPI_NONE = 2	/* no usable ACPI tables */
};

static __inline int
platform_can_decide(int bus_is_acpi, u_int acpi_report)
{

	return (!bus_is_acpi || acpi_report != PQ_ACPI_UNKNOWN);
}

static __inline int
platform_may_call_acpi(int bus_is_acpi, u_int acpi_report)
{

	return (bus_is_acpi && acpi_report == PQ_ACPI_TABLES);
}

/*
 * The decision, as one object that the kernel and the tests both use.
 * The kernel supplies the operations that touch the system (the lookup
 * of the identity of the platform and the console); the order of events
 * is here.
 *
 * A caller that needs the answer and may wait (a fix) calls
 * platform_quirks_get_flags(): it decides, if it can and nobody has.  A
 * caller that must not wait (a fault path) calls a peek.  Before the
 * decision an ACPI boot reads as "the safety quirks are in effect": the
 * nexus has not yet said what the machine is, and the safe answer is the
 * one that a missed quirk cannot panic or corrupt.  Nothing can map a BAR
 * then (the nexus reports before any device below it attaches), so it
 * costs nothing; and should a fix ever ask in that window (through
 * platform_quirks_get_flags(), not a peek), the decision keeps the
 * safety quirks on, whatever the machine turns out to be, so that
 * nothing is left without them.  A boot without ACPI reads as "no quirk"
 * until the first decision, which is made before any device attaches.
 */
struct platform_quirks_ops {
	int	(*bus_is_acpi)(void *arg);
	/* PQ_LOOKUP_*: fills in the identity of the platform. */
	int	(*lookup)(void *arg, struct platform_identity *id);
	void	(*announce)(void *arg, const char *msg);
	/* After the decision has been published. */
	void	(*published)(void *arg);
	void	*arg;
};

struct platform_quirks {
	const struct platform_quirks_ops *ops;
	volatile u_int	once;		/* PQ_BOOT_*, maybe with _EARLY */
	volatile u_int	acpi_report;	/* PQ_ACPI_* */
	/* Written by the decision, read only after it is published. */
	int		early;		/* a fix took the provisional answer */
	unsigned int	flags;		/* the quirks in effect */
	int		reason;		/* PQ_REASON_* */
	const char	*name;		/* the name of the platform, or NULL */
	const char	*reference;	/* the reference of the platform */
	const char	*near_name;	/* a row of its vendor, or NULL */
};

static __inline u_int
platform_quirks_word(const struct platform_quirks *pq)
{

	return (__atomic_load_n(&pq->once, __ATOMIC_ACQUIRE));
}

static __inline int
platform_quirks_is_decided(const struct platform_quirks *pq)
{

	return ((platform_quirks_word(pq) & ~PQ_BOOT_EARLY) == PQ_BOOT_DONE);
}

static __inline void
platform_quirks_wait(const struct platform_quirks *pq)
{

	while (!platform_quirks_is_decided(pq))
		PQ_SPINWAIT();
}

/* The decision.  Runs once, in the caller that moved the word to BUSY. */
static __inline void
platform_quirks_decide(struct platform_quirks *pq)
{
	const struct platform_quirks_ops *ops = pq->ops;
	struct platform_identity id;
	struct platform_quirk_result result;
	unsigned int flags;
	int lookup, reason;

	memset(&id, 0, sizeof(id));
	memset(&result, 0, sizeof(result));
	lookup = PQ_LOOKUP_ABSENT;
	if (platform_may_call_acpi(ops->bus_is_acpi(ops->arg),
	    __atomic_load_n(&pq->acpi_report, __ATOMIC_ACQUIRE))) {
		/* The ACPI tables are usable: look at them. */
		lookup = ops->lookup(ops->arg, &id);
	} else if (!ops->bus_is_acpi(ops->arg)) {
		/* No ACPI: look at the device tree, and at nothing else. */
		lookup = ops->lookup(ops->arg, &id);
	} else {
		/*
		 * An ACPI boot whose tables are not usable: there is no way
		 * to tell what the machine is, so it fails safe, without
		 * calling ACPICA.
		 */
		lookup = PQ_LOOKUP_FAILED;
	}
	if (lookup == PQ_LOOKUP_FOUND)
		platform_quirk_lookup(&id, &result);
	flags = result.flags;
	if (lookup == PQ_LOOKUP_FAILED || (lookup == PQ_LOOKUP_ABSENT &&
	    ops->bus_is_acpi(ops->arg))) {
		/*
		 * The tables cannot be read, or an ACPI boot has none: the
		 * platform cannot be told apart, so every safety quirk is
		 * in effect.
		 */
		reason = (lookup == PQ_LOOKUP_FAILED) ? PQ_REASON_UNREADABLE :
		    PQ_REASON_ABSENT;
		flags |= PQ_SAFETY_FLAGS;
	} else if (result.matched) {
		reason = PQ_REASON_MATCHED;
	} else if (ops->bus_is_acpi(ops->arg)) {
		reason = PQ_REASON_NOT_MATCHED;
	} else {
		reason = PQ_REASON_NO_ACPI;
	}
	/*
	 * A fix that took the provisional answer keeps it: the safety
	 * quirks stay on, even where the machine turns out not to need
	 * them.  pq->early was set before the word became BUSY.
	 */
	if (pq->early != 0)
		flags |= PQ_SAFETY_FLAGS;
	pq->flags = flags;
	pq->reason = reason;
	pq->name = result.name;
	pq->reference = result.reference;
	pq->near_name = result.near_name;
}

/*
 * Decide, if nobody has and it can be done now; if somebody is deciding,
 * wait for the published decision.
 */
static __inline void
platform_quirks_ensure(struct platform_quirks *pq)
{
	const struct platform_quirks_ops *ops = pq->ops;
	u_int w;

	w = platform_quirks_word(pq);
	if ((w & ~PQ_BOOT_EARLY) == PQ_BOOT_DONE)
		return;
	/* Somebody is deciding: wait for the decision, whatever else holds. */
	if ((w & ~PQ_BOOT_EARLY) == PQ_BOOT_BUSY) {
		platform_quirks_wait(pq);
		return;
	}
	if (!platform_can_decide(pq->ops->bus_is_acpi(pq->ops->arg),
	    __atomic_load_n(&pq->acpi_report, __ATOMIC_ACQUIRE)))
		return;
	while ((w & ~PQ_BOOT_EARLY) == PQ_BOOT_NEW) {
		if (__atomic_compare_exchange_n(&pq->once, &w,
		    PQ_BOOT_BUSY, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
			pq->early = (w & PQ_BOOT_EARLY) != 0;
			platform_quirks_decide(pq);
			__atomic_store_n(&pq->once, PQ_BOOT_DONE,
			    __ATOMIC_RELEASE);
			ops->published(ops->arg);
			return;
		}
	}
	platform_quirks_wait(pq);
}

/*
 * The arm64 nexus says whether the ACPI tables are usable, before any
 * device below it attaches.  The first report counts.
 */
static __inline void
platform_quirks_report(struct platform_quirks *pq, int usable)
{
	u_int expected = PQ_ACPI_UNKNOWN;

	(void)__atomic_compare_exchange_n(&pq->acpi_report, &expected,
	    usable ? PQ_ACPI_TABLES : PQ_ACPI_NONE, 0,
	    __ATOMIC_RELEASE, __ATOMIC_RELAXED);
	platform_quirks_ensure(pq);
}

/* What has been decided, and nothing else: no quirk before the decision. */
static __inline unsigned int
platform_quirks_decided_flags(const struct platform_quirks *pq)
{

	return (platform_quirks_is_decided(pq) ? pq->flags : PQ_QUIRK_NONE);
}

/*
 * The flags to act on without waiting.  Before the decision an ACPI
 * boot reads as the safety quirks, and a boot without ACPI as none.
 */
static __inline unsigned int
platform_quirks_peek_flags(const struct platform_quirks *pq)
{

	if (platform_quirks_is_decided(pq))
		return (pq->flags);
	return (pq->ops->bus_is_acpi(pq->ops->arg) ? PQ_SAFETY_FLAGS :
	    PQ_QUIRK_NONE);
}

/*
 * A fix that cannot yet be told the decision takes the provisional
 * answer and is remembered, in the word that guards the decision:
 * returns 1 then.  If the decision has been started or published in the
 * meantime the fix waits for it, and returns 0: it must use the decision.
 */
static __inline int
platform_quirks_take_provisional(struct platform_quirks *pq)
{
	u_int w;

	w = platform_quirks_word(pq);
	for (;;) {
		if ((w & ~PQ_BOOT_EARLY) != PQ_BOOT_NEW) {
			platform_quirks_wait(pq);
			return (0);
		}
		if ((w & PQ_BOOT_EARLY) != 0)
			return (1);
		if (__atomic_compare_exchange_n(&pq->once, &w,
		    w | PQ_BOOT_EARLY, 0, __ATOMIC_SEQ_CST,
		    __ATOMIC_RELAXED))
			return (1);
	}
}

/*
 * The flags, deciding them first if nobody has: what a fix asks for.  If
 * they still cannot be decided (an ACPI boot before the nexus has
 * reported), the fix gets the provisional answer, and that is remembered.
 */
static __inline unsigned int
platform_quirks_get_flags(struct platform_quirks *pq)
{

	platform_quirks_ensure(pq);
	if (!platform_quirks_is_decided(pq) &&
	    pq->ops->bus_is_acpi(pq->ops->arg))
		(void)platform_quirks_take_provisional(pq);
	return (platform_quirks_peek_flags(pq));
}

#ifdef	_KERNEL
/*
 * Is the quirk in effect?  platform_quirk_enabled() decides the quirks
 * of the platform first if nobody has, and waits for the decision if
 * somebody else is making it: it may block, and must not be called from
 * a fault or an interrupt context.  Before the decision an ACPI boot
 * reads as the safety quirks in effect (see struct platform_quirks) and a
 * boot without ACPI as none.
 *
 * platform_quirk_peek_enabled() is the same question without deciding
 * and without waiting: it is safe from any context, including a fault.
 */
#if defined(__aarch64__)
int	platform_quirk_enabled(unsigned int quirk);
int	platform_quirk_peek_enabled(unsigned int quirk);
unsigned int platform_quirk_flags(void);
const char *platform_quirk_platform_name(void);
const char *platform_quirk_reference(void);
const char *platform_quirk_reason(void);
#else
/*
 * An architecture without a registry has no quirk in effect: the shared
 * drivers ask the same way and are told that there is none.
 */
static __inline int
platform_quirk_enabled(unsigned int quirk __unused)
{

	return (0);
}

static __inline int
platform_quirk_peek_enabled(unsigned int quirk __unused)
{

	return (0);
}

static __inline unsigned int
platform_quirk_flags(void)
{

	return (PQ_QUIRK_NONE);
}

static __inline const char *
platform_quirk_platform_name(void)
{

	return (NULL);
}

static __inline const char *
platform_quirk_reference(void)
{

	return (NULL);
}

static __inline const char *
platform_quirk_reason(void)
{

	return (platform_reason_word(PQ_REASON_NOT_MATCHED));
}
#endif

/*
 * The arm64 nexus calls this once the ACPI tables are usable (or known
 * not to be), before any device below it attaches.  The first report
 * counts.
 */
#if defined(__aarch64__)
void	platform_quirks_acpi_tables(int usable);
#else
static __inline void
platform_quirks_acpi_tables(int usable __unused)
{
}
#endif

#endif	/* _KERNEL */

#endif	/* _SYS_PLATFORM_QUIRKS_H_ */
