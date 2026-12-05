/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Adversarial tests for the words of the registry: the names of the
 * quirks, the lists and the lines built from them, the value tables of the
 * knobs, and the messages for a value that is refused.  Every buffer size
 * from nothing up past what the text needs, with a canary after the buffer;
 * every byte value in the words; junk, empty, long, mixed case and
 * embedded NUL.  Each test compares with a reference written here.
 */

#include <sys/param.h>

#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>

#include <sys/platform_quirks.h>

#include "weird_common.h"

#define	RANDOM_CASES		20000
#define	FULL_SIZE		4096
#define	CANARY_SIZE		16
#define	BUF_SWEEP		600
#define	SHOWN_SIZE		PLATFORM_KNOB_SHOWN_SIZE
#define	MESSAGE_SIZE		PLATFORM_KNOB_MSG_SIZE
#define	WORD_LIMIT		31
#define	NUMBER_OF_REASONS	8
#define	ESCAPE_WIDTH		4
#define	PRINTABLE_FIRST		0x20
#define	PRINTABLE_LAST		0x7e
#define	PRINTABLE_COUNT		(PRINTABLE_LAST - PRINTABLE_FIRST + 1)
#define	CASE_BIT		0x20

static const struct platform_value mapping_values[] = {
	PLATFORM_PCIE_MAPPINGS_VALUES
};
static const struct platform_value fixup_values[] = {
	PLATFORM_ALIGN_FIXUP_VALUES
};

/* A buffer of "size" bytes with a canary after it. */
struct canary_buf {
	char	bytes[FULL_SIZE + CANARY_SIZE];
};

static void
canary_fill(struct canary_buf *b, size_t size)
{

	memset(b->bytes, WEIRD_CANARY, sizeof(b->bytes));
	(void)size;
}

/* Nothing was written after the first "size" bytes. */
static int
canary_intact(const struct canary_buf *b, size_t size)
{
	size_t i;

	for (i = size; i < sizeof(b->bytes); i++)
		if ((unsigned char)b->bytes[i] != WEIRD_CANARY)
			return (0);
	return (1);
}

/* The text is the first n-1 bytes of the full text, and a NUL. */
static void
check_truncation(const char *full, const struct canary_buf *b, size_t buflen,
    const char *what)
{
	size_t flen, want;

	ATF_REQUIRE(buflen > 0);
	flen = strlen(full);
	want = flen < buflen - 1 ? flen : buflen - 1;
	ATF_CHECK_MSG(canary_intact(b, buflen), "%s: wrote past %zu bytes",
	    what, buflen);
	ATF_CHECK_MSG(memchr(b->bytes, '\0', buflen) != NULL,
	    "%s: not terminated in %zu bytes", what, buflen);
	ATF_CHECK_MSG(strlen(b->bytes) <= want && memcmp(b->bytes, full,
	    strlen(b->bytes)) == 0, "%s: not a prefix at %zu: \"%s\"", what,
	    buflen, b->bytes);
}

/* The names of the quirks as the reference spells them. */
static void
reference_names(unsigned int flags, char *out, size_t outlen)
{
	static const struct {
		unsigned int	bit;
		const char	*name;
	} ref[] = {
		{ PQ_PCIE_ECAM_32BIT_READS, "pcie_ecam_32bit_reads" },
		{ PQ_PCIE_DEVICE_MAPPINGS, "pcie_device_mappings" },
		{ PQ_ALIGN_FIXUP, "align_fixup" },
	};
	u_int i;

	out[0] = '\0';
	for (i = 0; i < nitems(ref); i++) {
		if ((flags & ref[i].bit) == 0)
			continue;
		if (out[0] != '\0')
			strlcat(out, " ", outlen);
		strlcat(out, ref[i].name, outlen);
	}
}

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
	struct canary_buf b, big;
	char names[256], full[FULL_SIZE];
	const char *name, *ref, *near, *msg, *bigmsg;
	size_t buflen, fulllen;
	u_int r, f, n, e, a;

	for (r = 0; r < nitems(reasons); r++)
	for (f = 0; f < nitems(flagsets); f++)
	for (n = 0; n < 2; n++)
	for (e = 0; e < 2; e++)
	for (a = 0; a < 2; a++) {
		name = n ? "Acme Board" : NULL;
		ref = e ? "Acme erratum" : NULL;
		near = a ? "Acme Other" : NULL;
		reference_names(flagsets[f], names, sizeof(names));
		/* What the header documents. */
		full[0] = '\0';
		if (reasons[r] == PQ_REASON_MATCHED && name != NULL) {
			strlcat(full, "platform: Acme Board: ", sizeof(full));
			if (names[0] == '\0') {
				strlcat(full, "no quirk in effect; the fix for ",
				    sizeof(full));
				strlcat(full, ref != NULL ? ref :
				    "this platform", sizeof(full));
				strlcat(full, " is not in this kernel",
				    sizeof(full));
			} else {
				strlcat(full, names, sizeof(full));
				if (ref != NULL) {
					strlcat(full, " (", sizeof(full));
					strlcat(full, ref, sizeof(full));
					strlcat(full, ")", sizeof(full));
				}
			}
		} else if (reasons[r] == PQ_REASON_UNREADABLE ||
		    reasons[r] == PQ_REASON_ABSENT) {
			strlcat(full, "platform: unidentified: ",
			    sizeof(full));
			strlcat(full, names, sizeof(full));
			strlcat(full, " in effect, to be safe; check the "
			    "firmware tables, and see platform_quirks(4)",
			    sizeof(full));
		} else if (reasons[r] == PQ_REASON_NOT_MATCHED &&
		    near != NULL) {
			strlcat(full, "platform: firmware of Acme Other not "
			    "in the registry: no quirk in effect; check the "
			    "firmware tables and hw.platform.reason, and see "
			    "platform_quirks(4)", sizeof(full));
		}
		fulllen = strlen(full);
		canary_fill(&big, FULL_SIZE);
		bigmsg = platform_quirks_boot_message(reasons[r], name,
		    flagsets[f], ref, near, 0, big.bytes, FULL_SIZE);
		if (fulllen == 0) {
			ATF_CHECK_MSG(bigmsg == NULL, "reason %d: said \"%s\"",
			    reasons[r], bigmsg);
		} else {
			ATF_REQUIRE_MSG(bigmsg == big.bytes, "reason %d: "
			    "no line", reasons[r]);
			ATF_CHECK_STREQ(bigmsg, full);
		}
		for (buflen = 0; buflen <= fulllen + 3 && buflen < 400;
		    buflen++) {
			canary_fill(&b, buflen);
			msg = platform_quirks_boot_message(reasons[r], name,
			    flagsets[f], ref, near, 0, b.bytes, buflen);
			if (buflen == 0) {
				ATF_CHECK_EQ(msg, NULL);
				ATF_CHECK(canary_intact(&b, 0));
				continue;
			}
			ATF_CHECK_MSG(canary_intact(&b, buflen),
			    "reason %d: wrote past %zu", reasons[r], buflen);
			if (fulllen == 0) {
				ATF_CHECK_EQ(msg, NULL);
				ATF_CHECK_EQ(b.bytes[0], '\0');
			} else {
				ATF_CHECK(msg == b.bytes);
				check_truncation(full, &b, buflen, "message");
			}
		}
	}
}

/* Lower case of a character, spelled out so that the reference is not libc. */
static char
lower(char c)
{

	return (c >= 'A' && c <= 'Z' ? (char)(c | CASE_BIT) : c);
}

/* The reference: a name is the word, in any case, byte for byte. */
static int
reference_word(const char *word, const char *name)
{
	size_t i;

	for (i = 0; ; i++) {
		if (lower(word[i]) != lower(name[i]))
			return (0);
		if (word[i] == '\0')
			return (1);
	}
}

static int
reference_value(const struct platform_value *tab, const char *word,
    int *known)
{
	int i;

	for (i = 0; tab[i].name != NULL; i++)
		if (reference_word(word, tab[i].name)) {
			*known = 1;
			return (tab[i].value);
		}
	*known = 0;
	return (PQ_VALUE_AUTO);
}

static void
check_word(const struct platform_value *tab, const char *word)
{
	int known, rknown, value, rvalue, idx;

	/* Start from a value that is neither: the call must set it. */
	known = -7;
	value = platform_value_setting(tab, word, &known);
	rvalue = reference_value(tab, word, &rknown);
	ATF_CHECK_MSG(known == rknown && value == rvalue,
	    "word \"%s\": known %d value %d, expected %d %d", word, known,
	    value, rknown, rvalue);
	idx = platform_value_index(tab, word);
	ATF_CHECK_EQ(idx >= 0, rknown);
	/* The word is never used raw: unknown is "auto". */
	if (!known)
		ATF_CHECK_EQ(value, PQ_VALUE_AUTO);
	/* NULL for "known" is not a crash. */
	ATF_CHECK_EQ(platform_value_setting(tab, word, NULL), rvalue);
}

/*
 * Every word of one and two characters over every printable character, all
 * three-character words over the characters of the words and the digits,
 * every case of every word, near misses of every word, and junk: each
 * against a reference.
 */
ATF_TC_WITHOUT_HEAD(weird_value_words);
ATF_TC_BODY(weird_value_words, tc)
{
	static const char alphabet[] = "aAoOnNfFuUtT01 -_x";
	const struct platform_value *tab;
	char w[16], mixed[16];
	u_int a, b, c, t, mask, i, len, j;

	weird_seed(12);
	/* No word at all, and NULL. */
	ATF_CHECK_EQ(platform_value_index(mapping_values, NULL), -1);
	check_word(mapping_values, "");
	for (a = PRINTABLE_FIRST; a <= PRINTABLE_LAST; a++) {
		w[0] = (char)a;
		w[1] = '\0';
		check_word(mapping_values, w);
		for (b = PRINTABLE_FIRST; b <= PRINTABLE_LAST; b++) {
			w[1] = (char)b;
			w[2] = '\0';
			check_word(mapping_values, w);
		}
	}
	for (a = 0; a < sizeof(alphabet) - 1; a++)
		for (b = 0; b < sizeof(alphabet) - 1; b++)
			for (c = 0; c < sizeof(alphabet) - 1; c++) {
				w[0] = alphabet[a];
				w[1] = alphabet[b];
				w[2] = alphabet[c];
				w[3] = '\0';
				check_word(mapping_values, w);
				check_word(fixup_values, w);
			}
	for (t = 0; t < 2; t++) {
		tab = t == 0 ? mapping_values : fixup_values;
		for (i = 0; tab[i].name != NULL; i++) {
			len = (u_int)strlen(tab[i].name);
			/* Every case of every word. */
			for (mask = 0; mask < (1U << len); mask++) {
				for (j = 0; j < len; j++)
					mixed[j] = (mask & (1U << j)) != 0 ?
					    (char)(tab[i].name[j] & ~CASE_BIT) :
					    tab[i].name[j];
				mixed[len] = '\0';
				ATF_CHECK_EQ(platform_value_index(tab, mixed),
				    (int)i);
				ATF_CHECK_EQ(platform_value_setting(tab, mixed,
				    NULL), tab[i].value);
			}
			/* One byte short, one longer, and a neighbour. */
			memcpy(w, tab[i].name, len);
			w[len - 1] = '\0';
			ATF_CHECK(platform_value_index(tab, w) != (int)i);
			memcpy(w, tab[i].name, len);
			w[len] = ' ';
			w[len + 1] = '\0';
			ATF_CHECK_EQ(platform_value_index(tab, w), -1);
			w[0] = ' ';
			memcpy(w + 1, tab[i].name, len + 1);
			ATF_CHECK_EQ(platform_value_index(tab, w), -1);
			memcpy(w, tab[i].name, len + 1);
			w[len] = '\n';
			w[len + 1] = '\0';
			ATF_CHECK_EQ(platform_value_index(tab, w), -1);
			/* Every byte value in place of each letter. */
			for (j = 0; j < len; j++)
				for (a = 1; a < WEIRD_BYTE_VALUES; a++) {
					memcpy(w, tab[i].name, len + 1);
					w[j] = (char)a;
					check_word(tab, w);
				}
		}
	}
	/* Random junk of every length up to the size of a word and past it. */
	for (i = 0; i < RANDOM_CASES; i++) {
		char junk[2 * WORD_LIMIT];

		len = weird_below(sizeof(junk) - 1);
		for (j = 0; j < len; j++)
			junk[j] = (char)(1 + weird_below(WEIRD_BYTE_VALUES - 1));
		junk[len] = '\0';
		check_word(mapping_values, junk);
	}
}

/*
 * The numbers are not values: every number as text, and the number of each
 * word, is no word.
 */
ATF_TC_WITHOUT_HEAD(weird_numbers_are_not_words);
ATF_TC_BODY(weird_numbers_are_not_words, tc)
{
	char w[32];
	int v, known;

	for (v = -3; v <= 10; v++) {
		snprintf(w, sizeof(w), "%d", v);
		(void)platform_value_setting(mapping_values, w, &known);
		ATF_CHECK_MSG(known == 0, "\"%s\" taken", w);
		snprintf(w, sizeof(w), "0x%x", (unsigned)v);
		(void)platform_value_setting(mapping_values, w, &known);
		ATF_CHECK_EQ(known, 0);
	}
	(void)platform_value_setting(mapping_values, "+1", &known);
	ATF_CHECK_EQ(known, 0);
	(void)platform_value_setting(mapping_values, "true", &known);
	ATF_CHECK_EQ(known, 0);
}

/*
 * The names of the values, for every int near the ones the table has and
 * for the extremes, and the round trip of every word of both tables.
 */
ATF_TC_WITHOUT_HEAD(weird_value_names);
ATF_TC_BODY(weird_value_names, tc)
{
	const struct platform_value *tab;
	const char *name;
	int v, t, i, known;

	for (t = 0; t < 2; t++) {
		tab = t == 0 ? mapping_values : fixup_values;
		for (v = -3; v <= 3; v++) {
			name = platform_value_name(tab, v);
			ATF_CHECK_EQ(name != NULL, v >= PQ_VALUE_AUTO &&
			    v <= PQ_VALUE_ON);
		}
		ATF_CHECK_EQ(platform_value_name(tab, INT_MAX), NULL);
		ATF_CHECK_EQ(platform_value_name(tab, INT_MIN), NULL);
		for (i = 0; tab[i].name != NULL; i++) {
			ATF_CHECK_EQ(platform_value_setting(tab, tab[i].name,
			    &known), tab[i].value);
			ATF_CHECK_EQ(known, 1);
			ATF_CHECK_STREQ(platform_value_name(tab,
			    tab[i].value), tab[i].name);
		}
		/* The table ends with a NULL name, and has three words. */
		ATF_CHECK_EQ(i, 3);
	}
}

/* The list of the words, for every buffer size. */
ATF_TC_WITHOUT_HEAD(weird_value_list_every_buffer);
ATF_TC_BODY(weird_value_list_every_buffer, tc)
{
	struct canary_buf b;
	size_t buflen;
	u_int t;

	for (t = 0; t < 2; t++)
		for (buflen = 0; buflen < 24; buflen++) {
			canary_fill(&b, buflen);
			platform_value_list(t == 0 ? mapping_values :
			    fixup_values, b.bytes, buflen);
			if (buflen == 0) {
				ATF_CHECK(canary_intact(&b, 0));
				continue;
			}
			check_truncation("auto off on", &b, buflen, "list");
		}
}

/* The escape of a word, as the reference spells it. */
static void
reference_escape(const char *word, char *out, size_t outlen)
{
	char piece[8];
	size_t i;
	unsigned char c;

	out[0] = '\0';
	for (i = 0; word[i] != '\0'; i++) {
		c = (unsigned char)word[i];
		if (c >= PRINTABLE_FIRST && c <= PRINTABLE_LAST) {
			piece[0] = (char)c;
			piece[1] = '\0';
		} else
			snprintf(piece, sizeof(piece), "\\x%02x", c);
		strlcat(out, piece, outlen);
	}
}

/* Is "at" a place between two characters of the escaped text? */
static int
on_token_boundary(const char *full, size_t at)
{
	size_t pos;

	for (pos = 0; pos <= at; ) {
		if (pos == at)
			return (1);
		if (full[pos] == '\\')
			pos += ESCAPE_WIDTH;
		else
			pos++;
	}
	return (0);
}

/*
 * Every byte value, alone and in a word, is shown as the reference shows
 * it; a control character is never seen raw; the output of every buffer
 * size is the front of the full escape, cut between two characters and not
 * inside an escape, and ends in a NUL.
 */
ATF_TC_WITHOUT_HEAD(weird_escape_every_byte);
ATF_TC_BODY(weird_escape_every_byte, tc)
{
	struct canary_buf b;
	char word[8], full[FULL_SIZE];
	size_t buflen, got;
	u_int v;

	for (v = 1; v < WEIRD_BYTE_VALUES; v++) {
		word[0] = 'a';
		word[1] = (char)v;
		word[2] = 'z';
		word[3] = '\0';
		reference_escape(word, full, sizeof(full));
		for (buflen = 0; buflen <= strlen(full) + 3; buflen++) {
			canary_fill(&b, buflen);
			platform_value_escape(word, b.bytes, buflen);
			if (buflen == 0) {
				ATF_CHECK(canary_intact(&b, 0));
				continue;
			}
			check_truncation(full, &b, buflen, "escape");
			/* Never cut inside an escape: the cut is between tokens. */
			got = strlen(b.bytes);
			/* A literal backslash looks like the start of one. */
			ATF_CHECK_MSG(v == '\\' || on_token_boundary(full, got),
			    "byte %u buflen %zu cut at %zu", v, buflen, got);
			ATF_CHECK_MSG(strpbrk(b.bytes, "\n\r\t\033") == NULL,
			    "raw control byte shown for %u", v);
		}
		/* A buffer that is big enough holds all of it. */
		canary_fill(&b, FULL_SIZE);
		platform_value_escape(word, b.bytes, FULL_SIZE);
		ATF_CHECK_STREQ(b.bytes, full);
	}
}

/*
 * The messages for a refused value: for every byte value as the word, for
 * words of every length around the limit of a word, for the empty word
 * and for NULL, and for every buffer size, the message is NUL-terminated,
 * never longer than the buffer, a prefix of the full message, and starts
 * with the name of the knob.
 */
ATF_TC_WITHOUT_HEAD(weird_refusal_messages_are_bounded);
ATF_TC_BODY(weird_refusal_messages_are_bounded, tc)
{
	struct canary_buf b;
	char word[3 * WORD_LIMIT], full[FULL_SIZE];
	size_t len, buflen;
	u_int v, k, fn;

	for (fn = 0; fn < 2; fn++)
	for (v = 0; v < WEIRD_BYTE_VALUES; v++)
		for (len = 0; len <= 2 * WORD_LIMIT; len += WORD_LIMIT - 1) {
			memset(word, (int)(v == 0 ? 'q' : v), len);
			word[len] = '\0';
			for (k = 0; k < 2; k++) {
				if (k == 0)
					platform_value_invalid("knob.x",
					    "knob.x_values", mapping_values,
					    word, full, sizeof(full));
				else
					platform_value_too_long("knob.x",
					    "knob.x_values", mapping_values,
					    word, full, sizeof(full));
				ATF_CHECK(strncmp(full, "knob.x: ", 8) == 0);
				ATF_CHECK(strstr(full, "knob.x_values") !=
				    NULL);
				for (buflen = 0; buflen < 400; buflen += 7) {
					canary_fill(&b, buflen);
					if (k == 0)
						platform_value_invalid("knob.x",
						    "knob.x_values",
						    mapping_values, word,
						    b.bytes, buflen);
					else
						platform_value_too_long(
						    "knob.x", "knob.x_values",
						    mapping_values, word,
						    b.bytes, buflen);
					if (buflen == 0) {
						ATF_CHECK(canary_intact(&b, 0));
						continue;
					}
					check_truncation(full, &b, buflen,
					    k == 0 ? "invalid" : "too long");
				}
			}
			(void)fn;
		}
	/* NULL is shown as the empty word. */
	platform_value_invalid("knob.x", "knob.x_values", mapping_values, NULL,
	    full, sizeof(full));
	ATF_CHECK_STREQ(full, "knob.x: invalid value \"\"; expected auto, off, "
	    "on (knob.x_values)");
}

/*
 * A word is shown whole when it fits: the escape of a word of printable
 * characters, in a buffer one byte longer than the word, is the word.
 */
ATF_TC_WITHOUT_HEAD(weird_escape_shows_what_fits);
ATF_TC_BODY(weird_escape_shows_what_fits, tc)
{
	char out[SHOWN_SIZE];
	size_t len;
	char word[SHOWN_SIZE];

	memset(word, 'a', sizeof(word));
	for (len = 1; len < sizeof(word); len++) {
		word[len] = '\0';
		platform_value_escape(word, out, len + 1);
		ATF_CHECK_MSG(strlen(out) == len, "word of %zu characters in "
		    "%zu bytes shown as %zu characters", len, len + 1,
		    strlen(out));
		word[len] = 'a';
	}
}

/*
 * The refusal of a word that is too long, with the real names of the knobs
 * and the real sizes (a word of the limit, the message of the knob): the
 * message still tells where the list of the words is, whatever the bytes of
 * the word are.
 */
ATF_TC_WITHOUT_HEAD(weird_refusal_keeps_the_pointer_to_the_values);
ATF_TC_BODY(weird_refusal_keeps_the_pointer_to_the_values, tc)
{
	static const struct {
		const char	*knob;
		const char	*values;
	} knobs[] = {
		{ "hw.platform.pcie_mappings",
		    "hw.platform.pcie_mappings_values" },
		{ "machdep.align_fixup", "machdep.align_fixup_values" },
	};
	char word[WORD_LIMIT + 1], msg[MESSAGE_SIZE];
	char tail[64];
	u_int k, fill;

	for (k = 0; k < nitems(knobs); k++) {
		snprintf(tail, sizeof(tail), "(%s)", knobs[k].values);
		for (fill = 0; fill < 2; fill++) {
			memset(word, fill == 0 ? 'x' : '\n', WORD_LIMIT);
			word[WORD_LIMIT] = '\0';
			platform_value_too_long(knobs[k].knob, knobs[k].values,
			    mapping_values, word, msg, sizeof(msg));
			ATF_CHECK_MSG(strstr(msg, tail) != NULL, "%s with "
			    "%s: \"%s\"", knobs[k].knob, fill == 0 ?
			    "printable" : "control characters", msg);
			platform_value_invalid(knobs[k].knob, knobs[k].values,
			    mapping_values, word, msg, sizeof(msg));
			ATF_CHECK_MSG(strstr(msg, tail) != NULL, "%s invalid "
			    "with %s: \"%s\"", knobs[k].knob, fill == 0 ?
			    "printable" : "control characters", msg);
		}
	}
}

/*
 * A setting that is no word of the table (a number a debugger or a bad
 * write left in the variable) is neither on nor off nor automatic: it
 * activates nothing and refuses nothing.  Every setting near the words, the
 * extremes, every set of flags, and a mapping state of any non-zero value.
 */
ATF_TC_WITHOUT_HEAD(weird_nonsense_settings);
ATF_TC_BODY(weird_nonsense_settings, tc)
{
	static const int settings[] = { PQ_VALUE_AUTO, PQ_VALUE_OFF,
	    PQ_VALUE_ON, PQ_VALUE_ON + 1, PQ_VALUE_AUTO - 1, 2, -2, 42,
	    INT_MAX, INT_MIN };
	static const int mapped[] = { 0, 1, 2, -1, INT_MAX, INT_MIN };
	unsigned int mask, flags;
	u_int s, f, m, i;
	int expect;

	weird_seed(13);
	for (s = 0; s < nitems(settings); s++) {
		for (f = 0; f < 8; f++) {
			flags = f;
			ATF_CHECK_EQ(platform_pcie_mappings_active_in(
			    settings[s], flags),
			    (flags & PQ_PCIE_DEVICE_MAPPINGS) != 0 ||
			    settings[s] == PQ_VALUE_ON);
			for (m = 0; m < nitems(mapped); m++) {
				expect = (flags & PQ_ALIGN_FIXUP) != 0 ||
				    mapped[m] != 0;
				ATF_CHECK_EQ(platform_align_fixup_required_in(
				    flags, mapped[m]) != 0, expect);
				ATF_CHECK_EQ(platform_align_fixup_active_in(
				    settings[s], flags, mapped[m]) != 0,
				    expect || settings[s] == PQ_VALUE_ON);
			}
		}
	}
	for (i = 0; i < RANDOM_CASES; i++) {
		mask = weird_u32();
		flags = weird_u32();
		s = weird_below(nitems(settings));
		ATF_CHECK_EQ(platform_knob_active(settings[s], flags, mask),
		    (flags & mask) != 0 || settings[s] == PQ_VALUE_ON);
		ATF_CHECK_EQ(platform_knob_off_refused(settings[s], flags,
		    mask), settings[s] == PQ_VALUE_OFF && (flags & mask) != 0);
	}
	/* An empty mask asks about nothing. */
	ATF_CHECK_EQ(platform_knob_active(PQ_VALUE_OFF, UINT_MAX, 0), 0);
	ATF_CHECK_EQ(platform_knob_off_refused(PQ_VALUE_OFF, UINT_MAX, 0), 0);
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
	ATF_TP_ADD_TC(tp, weird_value_words);
	ATF_TP_ADD_TC(tp, weird_numbers_are_not_words);
	ATF_TP_ADD_TC(tp, weird_value_names);
	ATF_TP_ADD_TC(tp, weird_value_list_every_buffer);
	ATF_TP_ADD_TC(tp, weird_escape_every_byte);
	ATF_TP_ADD_TC(tp, weird_refusal_messages_are_bounded);
	ATF_TP_ADD_TC(tp, weird_escape_shows_what_fits);
	ATF_TP_ADD_TC(tp, weird_refusal_keeps_the_pointer_to_the_values);
	ATF_TP_ADD_TC(tp, weird_nonsense_settings);
	ATF_TP_ADD_TC(tp, weird_reason_words);

	return (atf_no_error());
}
