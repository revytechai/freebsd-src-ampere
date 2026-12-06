/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the messages that refuse a word of a knob: the escaping of
 * every byte, what fits, and the bounds of the message.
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
		{ "hw.platform.fixture",
		    "hw.platform.fixture_values" },
		{ "hw.platform.other", "hw.platform.other_values" },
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

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_escape_every_byte);
	ATF_TP_ADD_TC(tp, weird_refusal_messages_are_bounded);
	ATF_TP_ADD_TC(tp, weird_escape_shows_what_fits);
	ATF_TP_ADD_TC(tp, weird_refusal_keeps_the_pointer_to_the_values);
	return (atf_no_error());
}
