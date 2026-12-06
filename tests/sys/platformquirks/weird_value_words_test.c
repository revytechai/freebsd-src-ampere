/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the words of a knob: the words and the numbers that are not
 * words, the names, and the list at every buffer size.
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

/*
 * A setting that is no word of the table (a number a debugger or a bad
 * write left in the variable) is neither on nor off nor automatic: it
 * activates nothing and refuses nothing.  Every setting near the words, the
 * extremes and every set of flags.
 */
ATF_TC_WITHOUT_HEAD(weird_nonsense_settings);
ATF_TC_BODY(weird_nonsense_settings, tc)
{
	static const int settings[] = { PQ_VALUE_AUTO, PQ_VALUE_OFF,
	    PQ_VALUE_ON, PQ_VALUE_ON + 1, PQ_VALUE_AUTO - 1, 2, -2, 42,
	    INT_MAX, INT_MIN };
	unsigned int mask, flags;
	u_int s, i;

	weird_seed(13);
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

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_value_words);
	ATF_TP_ADD_TC(tp, weird_numbers_are_not_words);
	ATF_TP_ADD_TC(tp, weird_value_names);
	ATF_TP_ADD_TC(tp, weird_value_list_every_buffer);
	ATF_TP_ADD_TC(tp, weird_nonsense_settings);
	return (atf_no_error());
}
