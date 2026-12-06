/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What looking for the platform found, the reasons, and the boot line.
 */

#ifndef	_DEV_PLATFORM_QUIRKS_PQ_MESSAGE_H_
#define	_DEV_PLATFORM_QUIRKS_PQ_MESSAGE_H_

#include <dev/platform_quirks/pq_bits.h>
#include <dev/platform_quirks/pq_registry.h>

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
	int plural;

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
			/* More than one reference: more than one fix. */
			plural = reference != NULL && strstr(reference,
			    PLATFORM_REFERENCE_SEPARATOR) != NULL;
			if (plural) {
				strlcat(buf, "no quirk in effect; these fixes "
				    "are not in this kernel: ", buflen);
				strlcat(buf, reference, buflen);
				return (buf);
			}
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

#endif	/* _DEV_PLATFORM_QUIRKS_PQ_MESSAGE_H_ */
