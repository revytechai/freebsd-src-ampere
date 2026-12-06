/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the words of the quirks and of the reasons: the names are
 * words, the buffers they are written into at every size, the matrix of boot
 * lines, and the word of every reason.
 */

#include <sys/param.h>

#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>

#include <sys/platform_quirks.h>

#include "fixtures.h"
#include "weird_common.h"

#include "weird_words_common.h"

/*
 * The names are words: one bit each, different, not empty, with no space
 * in them (the list is space separated), only the characters of a sysctl
 * word; no bit but the ones that have a name has one; and the table lists
 * every quirk of the enumeration.
 */
ATF_TC_WITHOUT_HEAD(weird_the_names_are_words);
ATF_TC_BODY(weird_the_names_are_words, tc)
{
	const struct platform_quirk_name *names;
	size_t count, i, j;
	unsigned int known, bit;
	const char *c;

	names = platform_quirk_name_table(&count);
	known = 0;
	for (i = 0; i < count; i++) {
		ATF_CHECK(names[i].name != NULL && names[i].name[0] != '\0');
		ATF_CHECK_EQ(names[i].quirk & (names[i].quirk - 1), 0);
		ATF_CHECK(names[i].quirk != 0);
		ATF_CHECK_EQ(known & names[i].quirk, 0);
		known |= names[i].quirk;
		for (c = names[i].name; *c != '\0'; c++)
			ATF_CHECK_MSG((*c >= 'a' && *c <= 'z') ||
			    (*c >= '0' && *c <= '9') || *c == '_',
			    "name \"%s\" has the character %d", names[i].name,
			    *c);
		for (j = i + 1; j < count; j++)
			ATF_CHECK(strcmp(names[i].name, names[j].name) != 0);
	}
	ATF_CHECK_EQ(known, PQ_PCIE_ECAM_32BIT_READS |
	    PQ_PCIE_DEVICE_MAPPINGS | PQ_ALIGN_FIXUP);
	/* A quirk of the enumeration, and no other bit, has a name. */
	for (i = 0; i < sizeof(unsigned int) * 8; i++) {
		bit = 1U << i;
		ATF_CHECK_EQ(platform_quirk_name(bit) != NULL,
		    (known & bit) != 0);
	}
	/* A mask of two bits, none, and every bit is not a quirk. */
	ATF_CHECK_EQ(platform_quirk_name(PQ_QUIRK_NONE), NULL);
	ATF_CHECK_EQ(platform_quirk_name(known), NULL);
	ATF_CHECK_EQ(platform_quirk_name(PQ_ALIGN_FIXUP |
	    PQ_PCIE_DEVICE_MAPPINGS), NULL);
	ATF_CHECK_EQ(platform_quirk_name(UINT_MAX), NULL);
}

/*
 * The list of the names, for every set of bits (known and not) and every
 * buffer size from nothing to past the end: the names in the order of the
 * table, no more than the buffer, always a NUL, never a write past the
 * end, and a buffer of no size is not touched.
 */
ATF_TC_WITHOUT_HEAD(weird_flags_format_every_buffer);
ATF_TC_BODY(weird_flags_format_every_buffer, tc)
{
	struct canary_buf b;
	char full[FULL_SIZE];
	unsigned int flags;
	size_t buflen, fulllen;
	u_int i;

	weird_seed(10);
	for (i = 0; i < RANDOM_CASES / 100; i++) {
		flags = i < 64 ? i : weird_u32();
		reference_names(flags, full, sizeof(full));
		fulllen = strlen(full);
		for (buflen = 0; buflen <= fulllen + 3; buflen++) {
			canary_fill(&b, buflen);
			platform_quirk_flags_format(flags, b.bytes, buflen);
			if (buflen == 0) {
				ATF_CHECK(canary_intact(&b, 0));
				continue;
			}
			check_truncation(full, &b, buflen, "format");
			/* A buffer that is big enough holds all of it. */
			if (buflen > fulllen)
				ATF_CHECK_STREQ(b.bytes, full);
		}
	}
}

/* The value of the sysctl for every flag set, state and buffer size. */
ATF_TC_WITHOUT_HEAD(weird_flags_value_every_buffer);
ATF_TC_BODY(weird_flags_value_every_buffer, tc)
{
	static const int decided[] = { 0, 1, 2, -1, INT_MAX, INT_MIN };
	struct canary_buf b;
	char full[FULL_SIZE];
	unsigned int flags;
	size_t buflen, fulllen;
	u_int i, d;

	weird_seed(11);
	for (i = 0; i < 200; i++) {
		flags = i < 16 ? i : weird_u32();
		for (d = 0; d < nitems(decided); d++) {
			if (decided[d] == 0)
				strlcpy(full, "undecided", sizeof(full));
			else {
				reference_names(flags, full, sizeof(full));
				if (full[0] == '\0')
					strlcpy(full, "none", sizeof(full));
			}
			fulllen = strlen(full);
			for (buflen = 0; buflen <= fulllen + 3; buflen++) {
				canary_fill(&b, buflen);
				platform_quirks_flags_value(flags, decided[d],
				    b.bytes, buflen);
				if (buflen == 0) {
					ATF_CHECK(canary_intact(&b, 0));
					continue;
				}
				check_truncation(full, &b, buflen, "value");
			}
		}
	}
}

/* The line that the header documents for a reason; empty when none. */
static void
expected_line(int reason, unsigned int flags, const char *name,
    const char *ref, const char *near, char *full, size_t size)
{
	char names[256];

	reference_names(flags, names, sizeof(names));
	full[0] = '\0';
	if (reason == PQ_REASON_MATCHED && name != NULL) {
		strlcat(full, "platform: Acme Board: ", size);
		if (names[0] == '\0') {
			strlcat(full, "no quirk in effect; the fix for ", size);
			strlcat(full, ref != NULL ? ref : "this platform", size);
			strlcat(full, " is not in this kernel", size);
			return;
		}
		strlcat(full, names, size);
		if (ref != NULL) {
			strlcat(full, " (", size);
			strlcat(full, ref, size);
			strlcat(full, ")", size);
		}
	} else if (reason == PQ_REASON_UNREADABLE ||
	    reason == PQ_REASON_ABSENT) {
		strlcat(full, "platform: unidentified: ", size);
		strlcat(full, names, size);
		strlcat(full, " in effect, to be safe; check the firmware "
		    "tables, and see platform_quirks(4)", size);
	} else if (reason == PQ_REASON_NOT_MATCHED && near != NULL) {
		strlcat(full, "platform: firmware of Acme Other not in the "
		    "registry: no quirk in effect; check the firmware tables "
		    "and hw.platform.reason, and see platform_quirks(4)", size);
	}
}

/* The line in a buffer that is as big as it needs to be. */
static void
check_whole_line(int reason, unsigned int flags, const char *name,
    const char *ref, const char *near, const char *full)
{
	struct canary_buf big;
	const char *bigmsg;

	canary_fill(&big, FULL_SIZE);
	bigmsg = platform_quirks_boot_message(reason, name, flags, ref, near,
	    0, big.bytes, FULL_SIZE);
	if (full[0] == '\0') {
		ATF_CHECK_MSG(bigmsg == NULL, "reason %d: said \"%s\"", reason,
		    bigmsg);
		return;
	}
	ATF_REQUIRE_MSG(bigmsg == big.bytes, "reason %d: no line", reason);
	ATF_CHECK_STREQ(bigmsg, full);
}

/* The line in every buffer size: the front of it, and the canary intact. */
static void
check_short_lines(int reason, unsigned int flags, const char *name,
    const char *ref, const char *near, const char *full)
{
	struct canary_buf b;
	const char *msg;
	size_t buflen, fulllen;

	fulllen = strlen(full);
	for (buflen = 0; buflen <= fulllen + 3 && buflen < 400; buflen++) {
		canary_fill(&b, buflen);
		msg = platform_quirks_boot_message(reason, name, flags, ref,
		    near, 0, b.bytes, buflen);
		if (buflen == 0) {
			ATF_CHECK_EQ(msg, NULL);
			ATF_CHECK(canary_intact(&b, 0));
			continue;
		}
		ATF_CHECK_MSG(canary_intact(&b, buflen),
		    "reason %d: wrote past %zu", reason, buflen);
		if (fulllen == 0) {
			ATF_CHECK_EQ(msg, NULL);
			ATF_CHECK_EQ(b.bytes[0], '\0');
		} else {
			ATF_CHECK(msg == b.bytes);
			check_truncation(full, &b, buflen, "message");
		}
	}
}

/*
 * The line at boot, for every reason (and values that are none), every
 * set of flags, each of name, reference and near name given or not, and
 * every buffer size: the line that the header documents for the case, and
 * no line when it documents none; a short buffer gives the front of the
 * line; the canary is never touched.
 */
ATF_TC_WITHOUT_HEAD(weird_boot_message_matrix);
ATF_TC_BODY(weird_boot_message_matrix, tc)
{
	static const int reasons[NUMBER_OF_REASONS] = { PQ_REASON_MATCHED,
	    PQ_REASON_NOT_MATCHED, PQ_REASON_UNREADABLE, PQ_REASON_NO_ACPI,
	    PQ_REASON_UNDECIDED, PQ_REASON_ABSENT, -1, INT_MAX };
	static const unsigned int flagsets[] = { 0, PQ_PCIE_ECAM_32BIT_READS,
	    PQ_PCIE_DEVICE_MAPPINGS, PQ_ALIGN_FIXUP, PQ_SAFETY_FLAGS,
	    PQ_PCIE_ECAM_32BIT_READS | PQ_PCIE_DEVICE_MAPPINGS |
	    PQ_ALIGN_FIXUP, UINT_MAX, 1U << 20 };
	char full[FULL_SIZE];
	const char *name, *ref, *near;
	u_int r, f, n, e, a;

	for (r = 0; r < nitems(reasons); r++)
	for (f = 0; f < nitems(flagsets); f++)
	for (n = 0; n < 2; n++)
	for (e = 0; e < 2; e++)
	for (a = 0; a < 2; a++) {
		name = n ? "Acme Board" : NULL;
		ref = e ? "Acme erratum" : NULL;
		near = a ? "Acme Other" : NULL;
		expected_line(reasons[r], flagsets[f], name, ref, near, full,
		    sizeof(full));
		check_whole_line(reasons[r], flagsets[f], name, ref, near,
		    full);
		check_short_lines(reasons[r], flagsets[f], name, ref, near,
		    full);
	}
}

/* The word of every reason, and of every number that is none. */
ATF_TC_WITHOUT_HEAD(weird_reason_words);
ATF_TC_BODY(weird_reason_words, tc)
{
	static const struct {
		int		reason;
		const char	*word;
	} words[] = {
		{ PQ_REASON_MATCHED, "matched" },
		{ PQ_REASON_NOT_MATCHED, "not matched" },
		{ PQ_REASON_UNREADABLE, "tables unreadable (fail safe)" },
		{ PQ_REASON_NO_ACPI, "no ACPI (device tree)" },
		{ PQ_REASON_UNDECIDED, "not yet decided" },
		{ PQ_REASON_ABSENT, "identity table absent (fail safe)" },
		{ -1, "unknown reason" },
		{ NUMBER_OF_REASONS, "unknown reason" },
		{ INT_MAX, "unknown reason" },
		{ INT_MIN, "unknown reason" },
	};
	u_int i;

	for (i = 0; i < nitems(words); i++)
		ATF_CHECK_STREQ(platform_reason_word(words[i].reason),
		    words[i].word);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_the_names_are_words);
	ATF_TP_ADD_TC(tp, weird_flags_format_every_buffer);
	ATF_TP_ADD_TC(tp, weird_flags_value_every_buffer);
	ATF_TP_ADD_TC(tp, weird_boot_message_matrix);
	ATF_TP_ADD_TC(tp, weird_reason_words);
	return (atf_no_error());
}
