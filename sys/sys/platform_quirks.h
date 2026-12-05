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
 * The device windows of a platform: the ranges of physical addresses where
 * its PCIe devices are, [start, end).  The forced device mappings are for
 * these ranges only, and a range that overlaps RAM is never in a window,
 * see lkpi_pcie_mappings_in_ram().  The windows belong to the row of the
 * platform: a correction on another system is one more row, with its own
 * windows, and no change to the fix.
 *
 * A platform whose windows are not known (it could not be told apart, or
 * its row carries none) has no windows, and every range that is not RAM
 * is taken for one: the safe answer, because a mapping that is forced
 * where it need not be costs speed, and one that is not forced where it
 * must be corrupts a write.
 */
struct platform_window {
	uint64_t	start;		/* the first address of the window */
	uint64_t	end;		/* the first address after it */
};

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
	/* The device windows of the platform: NULL when not known. */
	const struct platform_window	*windows;
	size_t			nwindows;
};

/*
 * The bit that a fix gives to the platforms of the registry: one line per
 * fix, so that two fixes for one platform can be added without touching
 * the same lines.  A fix that is not there yet has no bit, and the
 * platform is then matched with no quirk in effect.
 */

/* The 32-bit ECAM configuration reads. */
#define	PQ_ALTRA_32BIT_READS	0

/* The forced device mappings. */
#define	PQ_ALTRA_MAPPINGS	PQ_PCIE_DEVICE_MAPPINGS

/* The alignment fault fixup. */
#define	PQ_ALTRA_ALIGN_FIXUP	PQ_ALIGN_FIXUP

/*
 * The device windows of the Ampere Altra: below 2 GiB, and the two high
 * windows at 0x2000_0000_0000 and 0x6000_0000_0000.
 */
#define	PQ_ALTRA_WINDOW_LOW_END		0x80000000UL
#define	PQ_ALTRA_WINDOW_HIGH0_START	0x200000000000UL
#define	PQ_ALTRA_WINDOW_HIGH0_END	0x400000000000UL
#define	PQ_ALTRA_WINDOW_HIGH1_START	0x600000000000UL
#define	PQ_ALTRA_WINDOW_HIGH1_END	0x800000000000UL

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
	static const struct platform_window altra_windows[] = {
		{ 0, PQ_ALTRA_WINDOW_LOW_END },
		{ PQ_ALTRA_WINDOW_HIGH0_START, PQ_ALTRA_WINDOW_HIGH0_END },
		{ PQ_ALTRA_WINDOW_HIGH1_START, PQ_ALTRA_WINDOW_HIGH1_END },
	};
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
			.windows = altra_windows,
			.nwindows = sizeof(altra_windows) /
			    sizeof(altra_windows[0]),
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
	/*
	 * The device windows of the first matching row that has any, or
	 * NULL: then every range that is not RAM is taken for one.
	 */
	const struct platform_window	*windows;
	size_t		nwindows;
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
	result->windows = NULL;
	result->nwindows = 0;
	for (i = 0; i < count; i++) {
		if (!platform_identity_matches(&table[i].match, id))
			continue;
		if (result->windows == NULL && table[i].windows != NULL &&
		    table[i].nwindows != 0) {
			result->windows = table[i].windows;
			result->nwindows = table[i].nwindows;
		}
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
 * The value of a knob: automatic, on or off.  The words are the values:
 * a number is never taken, so that what a knob says is what it means.
 */
enum platform_value_word {
	PQ_VALUE_AUTO = -1,
	PQ_VALUE_OFF = 0,
	PQ_VALUE_ON = 1
};

/*
 * The sizes of what a write of a knob carries and what is said about it.
 * A word is at most PLATFORM_KNOB_WORD_SIZE - 1 bytes; each byte of it is
 * shown as one character or, when it is not printable, as four ("\x1f"),
 * so that the longest word, shown whole, fits in PLATFORM_KNOB_SHOWN_SIZE;
 * and the message that names the knob, shows the word, and lists the
 * words that are accepted and where to see the list fits in
 * PLATFORM_KNOB_MSG_SIZE, whatever the bytes of the word are.
 */
#define	PLATFORM_KNOB_WORD_SIZE		32
#define	PLATFORM_KNOB_SHOWN_SIZE	(4 * PLATFORM_KNOB_WORD_SIZE)
#define	PLATFORM_KNOB_MSG_SIZE		256

struct platform_value {
	const char	*name;
	int		value;
};

/*
 * The value table of a knob: the words a knob takes.  Each knob has its
 * own table, spelled out, so that the words of one knob can be changed
 * without changing the words of another: the loader tunable, the sysctl
 * and the tests of a knob read the same table, and cannot disagree about
 * what a value is called.
 */
#define	PLATFORM_PCIE_MAPPINGS_VALUES					\
	{ "auto",	PQ_VALUE_AUTO },				\
	{ "off",	PQ_VALUE_OFF },					\
	{ "on",	PQ_VALUE_ON },						\
	{ NULL,		PQ_VALUE_OFF }

#define	PLATFORM_ALIGN_FIXUP_VALUES					\
	{ "auto",	PQ_VALUE_AUTO },				\
	{ "off",	PQ_VALUE_OFF },					\
	{ "on",	PQ_VALUE_ON },						\
	{ NULL,		PQ_VALUE_OFF }

/*
 * The shared value-table helper: the index of a name in the table, or -1
 * when the name is not in it.
 */
static __inline int
platform_value_index(const struct platform_value *tab, const char *name)
{
	int i;

	if (name != NULL) {
		for (i = 0; tab[i].name != NULL; i++)
			if (strcasecmp(tab[i].name, name) == 0)
				return (i);
	}
	return (-1);
}

/*
 * The value a name stands for.  A name that is not in the table falls
 * back to "auto" and "known" is cleared, so that the caller can say so;
 * a name is never used raw.
 */
static __inline int
platform_value_setting(const struct platform_value *tab, const char *name,
    int *known)
{
	int i;

	i = platform_value_index(tab, name);
	if (i < 0) {
		if (known != NULL)
			*known = 0;
		return (PQ_VALUE_AUTO);
	}
	if (known != NULL)
		*known = 1;
	return (tab[i].value);
}

/* The name a value stands for, or NULL when it is not in the table. */
static __inline const char *
platform_value_name(const struct platform_value *tab, int value)
{
	int i;

	for (i = 0; tab[i].name != NULL; i++)
		if (tab[i].value == value)
			return (tab[i].name);
	return (NULL);
}

/* A value table as a printable list, for a _values sysctl. */
static __inline void
platform_value_list(const struct platform_value *tab, char *buf, size_t buflen)
{
	int i;

	if (buflen == 0)
		return;
	buf[0] = '\0';
	for (i = 0; tab[i].name != NULL; i++) {
		if (i > 0)
			strlcat(buf, " ", buflen);
		strlcat(buf, tab[i].name, buflen);
	}
}

/*
 * The word of an "active" sysctl: on or off, from the value table of the
 * knob, so that it says what the knob says.  A table that has no word for
 * the value falls back to the plain word.
 */
static __inline const char *
platform_active_word(const struct platform_value *tab, int active)
{
	const char *name;

	name = platform_value_name(tab, active ? PQ_VALUE_ON : PQ_VALUE_OFF);
	if (name != NULL)
		return (name);
	return (active ? "on" : "off");
}

/*
 * Is what a write carries one word, and nothing else?  The bytes are
 * copied by length and then read as a string, so a NUL inside the write
 * would hide whatever follows it: "on", a NUL and more bytes would be
 * taken as "on".  One NUL at the end is what a client that writes its
 * string with the terminator sends, and is tolerated.
 */
static __inline int
platform_word_is_clean(const char *word, size_t len)
{
	size_t n;

	n = strnlen(word, len);
	if (n == len)
		return (1);
	return (n + 1 == len);
}

/*
 * The word as it is shown: the control characters are escaped, so that a
 * value with a newline in it cannot make the message look like two
 * messages, and so that every byte of the value is seen.
 */
#define	PLATFORM_PRINTABLE_FIRST	0x20	/* the space */
#define	PLATFORM_PRINTABLE_LAST		0x7e	/* the tilde */
#define	PLATFORM_ESCAPE_SIZE		4	/* a backslash, x, two digits */
#define	PLATFORM_NIBBLE_SHIFT		4
#define	PLATFORM_NIBBLE_MASK		0xf

static __inline void
platform_value_escape(const char *word, char *buf, size_t buflen)
{
	static const char hex[] = "0123456789abcdef";
	size_t i, n;
	unsigned char c;

	if (buflen == 0)
		return;
	n = 0;
	for (i = 0; word[i] != '\0'; i++) {
		c = (unsigned char)word[i];
		if (c >= PLATFORM_PRINTABLE_FIRST &&
		    c <= PLATFORM_PRINTABLE_LAST) {
			/* One character, and the NUL that ends the text. */
			if (n + 1 >= buflen)
				break;
			buf[n++] = (char)c;
			continue;
		}
		/* "\\x" and two digits, and the NUL that ends the text. */
		if (n + PLATFORM_ESCAPE_SIZE >= buflen)
			break;
		buf[n++] = '\\';
		buf[n++] = 'x';
		buf[n++] = hex[c >> PLATFORM_NIBBLE_SHIFT];
		buf[n++] = hex[c & PLATFORM_NIBBLE_MASK];
	}
	buf[n] = '\0';
}

/*
 * The tail of the message: the words that are accepted, and where the
 * list is to be seen.
 */
static __inline void
platform_value_expected(const char *values_knob,
    const struct platform_value *tab, char *buf, size_t buflen)
{
	int i;

	for (i = 0; tab[i].name != NULL; i++) {
		strlcat(buf, i > 0 ? ", " : " ", buflen);
		strlcat(buf, tab[i].name, buflen);
	}
	strlcat(buf, " (", buflen);
	strlcat(buf, values_knob, buflen);
	strlcat(buf, ")", buflen);
}

/*
 * The message for a value that is not in the table: what was asked for,
 * what would have been accepted, and where the list is to be seen.  An
 * error that says nothing of the kind leaves the reader guessing.
 */
static __inline void
platform_value_invalid(const char *knob, const char *values_knob,
    const struct platform_value *tab, const char *value, char *buf,
    size_t buflen)
{
	char shown[PLATFORM_KNOB_SHOWN_SIZE];

	if (buflen == 0)
		return;
	platform_value_escape(value != NULL ? value : "", shown,
	    sizeof(shown));
	strlcpy(buf, knob, buflen);
	strlcat(buf, ": invalid value \"", buflen);
	strlcat(buf, shown, buflen);
	strlcat(buf, "\"; expected", buflen);
	platform_value_expected(values_knob, tab, buf, buflen);
}

/*
 * The message for a value that is too long to be a word: as much of it as
 * fits, and the words that are accepted.
 */
static __inline void
platform_value_too_long(const char *knob, const char *values_knob,
    const struct platform_value *tab, const char *word, char *buf,
    size_t buflen)
{
	char shown[PLATFORM_KNOB_SHOWN_SIZE];

	if (buflen == 0)
		return;
	platform_value_escape(word, shown, sizeof(shown));
	strlcpy(buf, knob, buflen);
	strlcat(buf, ": value too long (\"", buflen);
	strlcat(buf, shown, buflen);
	strlcat(buf, "\"); expected", buflen);
	platform_value_expected(values_knob, tab, buf, buflen);
}

/*
 * Is a knob in effect?  The platform wins: where a quirk is in effect,
 * "off" is refused, because the quirk is what keeps a fault from
 * happening.  Otherwise the setting decides.
 */
static __inline int
platform_knob_active(int setting, unsigned int flags, unsigned int mask)
{

	if ((flags & mask) != 0)
		return (1);
	return (setting == PQ_VALUE_ON);
}

/*
 * Was "off" refused, because the platform needs the quirk the knob
 * covers?
 */
static __inline int
platform_knob_off_refused(int setting, unsigned int flags, unsigned int mask)
{

	return (setting == PQ_VALUE_OFF && (flags & mask) != 0);
}

/*
 * The state of the knobs, in one place, so that the kernel and the tests
 * cannot disagree about it.  The setting and the flags are given as
 * arguments: the kernel passes the setting it has and the flags it has
 * read, the tests pass the ones of the case at hand.
 */

/*
 * Are the forced device mappings in effect?  Where the quirk of the
 * platform is in effect, or where the operator asked for them.
 */
static __inline int
platform_pcie_mappings_active_in(int setting, unsigned int flags)
{

	return (platform_knob_active(setting, flags, PQ_PCIE_DEVICE_MAPPINGS));
}

/*
 * Is the alignment fault fixup required?  Where the quirk of the platform
 * is in effect, or where the forced device mappings are in effect: a
 * mapping of Device memory takes an alignment fault on an unaligned
 * access, and the kernel cannot emulate that for a program.  A required
 * fixup is one that cannot be turned off.
 */
static __inline int
platform_align_fixup_required_in(unsigned int flags, int mappings_active)
{

	if ((flags & PQ_ALIGN_FIXUP) != 0)
		return (1);
	return (mappings_active);
}

/*
 * Is the alignment fault fixup in effect?  Where it is required, or where
 * the operator asked for it.  The fixup that is only asked for can be
 * turned off again; the required one cannot.
 */
static __inline int
platform_align_fixup_active_in(int setting, unsigned int flags,
    int mappings_active)
{

	if (platform_align_fixup_required_in(flags, mappings_active))
		return (1);
	return (setting == PQ_VALUE_ON);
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
	/* The device windows of the platform, or NULL: all but RAM. */
	const struct platform_window	*windows;
	size_t		nwindows;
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
	/*
	 * The windows are those of the row that matched.  A platform that
	 * was not told apart has none: every range that is not RAM.
	 */
	pq->windows = (lookup == PQ_LOOKUP_FOUND && result.matched) ?
	    result.windows : NULL;
	pq->nwindows = pq->windows != NULL ? result.nwindows : 0;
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
 * The device windows of the platform, without deciding and without
 * waiting: the windows of the row that matched, or NULL, which stands for
 * every range that is not RAM.  Before the decision nothing is known, so
 * the answer is the safe one.
 */
static __inline const struct platform_window *
platform_quirks_peek_windows(const struct platform_quirks *pq, size_t *count)
{

	if (platform_quirks_is_decided(pq) && pq->windows != NULL) {
		*count = pq->nwindows;
		return (pq->windows);
	}
	*count = 0;
	return (NULL);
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

/*
 * Are the forced device mappings of a platform in effect?  The state of
 * the registry, deciding it first if nobody has: the decision is made
 * before any device attaches, and a mapping that asks before the platform
 * is known takes the provisional answer, which is remembered, so that the
 * state does not change under a driver that has already mapped.
 */
static __inline int
platform_pcie_mappings_active_of(struct platform_quirks *pq, int setting)
{

	return (platform_pcie_mappings_active_in(setting,
	    platform_quirks_get_flags(pq)));
}

/*
 * The same question without deciding: for the fault path, which must not
 * wait, and for the state before the decision is made.
 */
static __inline int
platform_pcie_mappings_peek_of(struct platform_quirks *pq, int setting)
{

	return (platform_pcie_mappings_active_in(setting,
	    platform_quirks_peek_flags(pq)));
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
const struct platform_window *platform_quirk_device_windows(size_t *count);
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

static __inline const struct platform_window *
platform_quirk_device_windows(size_t *count)
{

	*count = 0;
	return (NULL);
}
#endif

/*
 * The quirks that have been decided, without deciding: before the
 * decision there are none.
 */
unsigned int platform_quirk_decided_flags(void);

/*
 * The value table of a knob: one table per knob, so that a knob that
 * takes other words than another knob does not change what that other
 * knob takes.  The loader tunable, the sysctl and the tests read the
 * same table, so that they cannot disagree about what a value is called.
 */
extern const struct platform_value platform_pcie_mappings_values[];
extern const struct platform_value platform_align_fixup_values[];

/*
 * A knob: what it is called, and the words it takes.
 */
struct platform_knob {
	const char	*name;		/* the name of the knob */
	const char	*values_name;	/* the name of its _values knob */
	const struct platform_value *values;	/* the words it takes */
};

/*
 * The words of one request: the word that was asked for, and the message
 * that says what was wrong with it.  They belong to the caller, so that
 * two requests cannot mix them up.
 */
struct platform_knob_words {
	char	word[PLATFORM_KNOB_WORD_SIZE];	/* the word that was asked for */
	/* The message for a word that is not one. */
	char	msg[PLATFORM_KNOB_MSG_SIZE];
};

/*
 * Are the device mappings of the platform forced?  The knob of the
 * forced mappings is "auto", "on" or "off"; the platform wins, so that
 * "off" is refused where the platform needs them.
 */
int	platform_pcie_mappings_active(void);

/*
 * The forced device mappings as the decided flags make them: before the
 * decision there are none, and a decision that matched no row leaves
 * them off.  The name says which flags are read, not whether a decision
 * was made: platform_quirks_decided_flags() says that, and the state of
 * the registry says whether the decision has been made.
 */
int	platform_pcie_mappings_active_from_decided_flags(void);

/*
 * The forced device mappings without deciding: for the fault path, which
 * must not wait.
 */
int	platform_pcie_mappings_peek(void);

/*
 * The word of a knob, from a request: the value of the word, and the word
 * itself in "word".  A word that is not in the table is said on the
 * console, with the words that are accepted, and EINVAL is returned.
 */
int	platform_knob_word(SYSCTL_HANDLER_ARGS, const struct platform_knob *k,
	    struct platform_knob_words *w, int *value);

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
