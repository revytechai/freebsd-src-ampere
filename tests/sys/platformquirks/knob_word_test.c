/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests of the words that a knob takes, run on the code of the kernel:
 * extract_kernel.sh takes platform_knob_word() and platform_string_sysctl()
 * out of sys/dev/platform_quirks/pq_knob.c, whole, and this file supplies what
 * they stand on (a sysctl request that can be read and written from here,
 * the console, and a knob of its own with a value table of its own).
 *
 * The words that go into the knob are junk, empty, too long, mixed case and
 * embedded NUL.  The knobs of the domains are tested with the domains.
 */

#include <sys/param.h>

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <sys/platform_quirks.h>

#include "fixtures.h"
#include "sysctl_fake.h"

#define	WORD_LIMIT		(PLATFORM_KNOB_WORD_SIZE - 1)
#define	LONGEST_WORD		70
#define	JUNK_LENGTH		48
#define	NONSENSE_SETTING	42

/* What the code of the kernel declares in the headers of the kernel. */
int platform_string_sysctl(SYSCTL_HANDLER_ARGS, const char *value);
int platform_knob_word(SYSCTL_HANDLER_ARGS, const struct platform_knob *k,
    struct platform_knob_words *w, int *value);

/* The code of the kernel. */
#define	printf	console_printf
#include "knob_extract.inc"
#undef printf

/*
 * A knob of the tests: a value table of its own, the setting it keeps, and
 * the handler a domain writes for it, which gives the word of the request
 * to platform_knob_word() and keeps the value.
 */
static const struct platform_value fixture_values[] = {
	FIXTURE_KNOB_VALUES
};

static struct platform_knob fixture_knob = {
	.name = "hw.platform.fixture",
	.values_name = "hw.platform.fixture_values",
	.values = fixture_values,
};

static int fixture_setting = PQ_VALUE_AUTO;

static int
fixture_knob_sysctl(SYSCTL_HANDLER_ARGS)
{
	struct platform_knob_words w;
	int error, setting;

	error = platform_knob_word(oidp, arg1, arg2, req, &fixture_knob, &w,
	    &setting);
	if (error != 0)
		return (error);
	atomic_store_int(&fixture_setting, setting);
	return (0);
}

/* The state before a case: the console empty, the knob automatic. */
static void
state_reset(void)
{

	console[0] = '\0';
	atomic_store_int(&fixture_setting, PQ_VALUE_AUTO);
}

static const char *
setting_word(int setting)
{
	const char *name;

	name = platform_value_name(fixture_values, setting);
	return (name != NULL ? name : "?");
}

/* The reference: a word is the whole write, any case, one trailing NUL ok. */
static int
reference_known(const char *bytes, size_t len, int *value)
{
	static const struct {
		const char	*name;
		int		value;
	} words[] = { { "auto", PQ_VALUE_AUTO }, { "off", PQ_VALUE_OFF },
	    { "on", PQ_VALUE_ON } };
	size_t i, j, n;

	n = len;
	if (n > 0 && bytes[n - 1] == '\0')
		n--;
	for (i = 0; i < nitems(words); i++) {
		if (strlen(words[i].name) != n)
			continue;
		for (j = 0; j < n; j++)
			if ((bytes[j] | CASE_BIT) != words[i].name[j])
				break;
		if (j == n) {
			*value = words[i].value;
			return (1);
		}
	}
	return (0);
}

/*
 * The write of a word, at every length from nothing to past the size of
 * a word: nothing is read past what was written; the word of the limit is
 * a word that is not one, and the word one longer is too long; each says so
 * on the console and changes nothing.
 */
ATF_TC_WITHOUT_HEAD(sysctl_word_every_length);
ATF_TC_BODY(sysctl_word_every_length, tc)
{
	struct fake_req f;
	char word[LONGEST_WORD + 1], shown[LONGEST_WORD + 1];
	size_t len;
	int error;

	for (len = 0; len <= LONGEST_WORD; len++) {
		state_reset();
		memset(word, 'z', sizeof(word));
		error = write_with(fixture_knob_sysctl, word, len, 0,
		    &f);
		ATF_CHECK_EQ(error, EINVAL);
		ATF_CHECK_EQ(f.overread, 0);
		ATF_CHECK_EQ(atomic_load_int(&fixture_setting),
		    PQ_VALUE_AUTO);
		if (len == 0) {
			ATF_CHECK(strstr(console, "invalid value \"\"") !=
			    NULL);
			ATF_CHECK_EQ(f.bytes_in, 0);
		} else if (len <= WORD_LIMIT) {
			ATF_CHECK_MSG(strstr(console, "invalid value") !=
			    NULL && strstr(console, "too long") == NULL,
			    "len %zu: %s", len, console);
			ATF_CHECK_EQ(f.bytes_in, len);
		} else {
			/* Too long: the first WORD_LIMIT bytes are shown. */
			memset(shown, 'z', WORD_LIMIT);
			shown[WORD_LIMIT] = '\0';
			ATF_CHECK_MSG(strstr(console, "value too long") !=
			    NULL && strstr(console, shown) != NULL,
			    "len %zu: %s", len, console);
			memset(shown, 'z', WORD_LIMIT + 1);
			shown[WORD_LIMIT + 1] = '\0';
			ATF_CHECK(strstr(console, shown) == NULL);
			ATF_CHECK_EQ(f.bytes_in, WORD_LIMIT);
		}
		/* One message, one line. */
		ATF_CHECK_EQ(strchr(console, '\n') + 1,
		    console + strlen(console));
	}
}

/* Every word of the table, in every case, is accepted and stored. */
ATF_TC_WITHOUT_HEAD(sysctl_words_are_stored);
ATF_TC_BODY(sysctl_words_are_stored, tc)
{
	static const char *const words[] = { "auto", "AUTO", "Auto", "aUtO",
	    "off", "OFF", "Off", "oFF", "on", "ON", "On", "oN" };
	char terminated[8];
	u_int i;
	int expect;

	for (i = 0; i < nitems(words); i++) {
		state_reset();
		atomic_store_int(&fixture_setting,
		    NONSENSE_SETTING);
		expect = strncasecmp(words[i], "auto", 4) == 0 ?
		    PQ_VALUE_AUTO : strncasecmp(words[i], "off", 3) == 0 ?
		    PQ_VALUE_OFF : PQ_VALUE_ON;
		ATF_CHECK_EQ(write_str(fixture_knob_sysctl,
		    words[i]), 0);
		ATF_CHECK_EQ(atomic_load_int(&fixture_setting),
		    expect);
		ATF_CHECK_STREQ(console, "");
		/* A write that carries its NUL is the same word. */
		atomic_store_int(&fixture_setting,
		    NONSENSE_SETTING);
		memcpy(terminated, words[i], strlen(words[i]) + 1);
		ATF_CHECK_EQ(write_with(fixture_knob_sysctl,
		    terminated, strlen(words[i]) + 1, 0,
		    &(struct fake_req){ 0 }), 0);
		ATF_CHECK_EQ(atomic_load_int(&fixture_setting),
		    expect);
	}
}

/*
 * Near misses of the words: a space, a newline or a NUL at either end of a
 * word, a letter more or less, and a number, are refused and leave the
 * setting as it was.
 */
ATF_TC_WITHOUT_HEAD(sysctl_near_misses_are_refused);
ATF_TC_BODY(sysctl_near_misses_are_refused, tc)
{
	static const char *const bad[] = { " on", "on ", "on\n", "\non", "o",
	    "onn", "of", "offf", "au", "autoo", "1", "0", "-1", "true",
	    "yes", "on,off", "on off", "\t", " ", "on\r\n", "\xc3\xb4n",
	    "0x1", "ON\x01" };
	u_int i;

	for (i = 0; i < nitems(bad); i++) {
		state_reset();
		atomic_store_int(&fixture_setting,
		    PQ_VALUE_ON);
		ATF_CHECK_MSG(write_str(fixture_knob_sysctl,
		    bad[i]) == EINVAL, "\"%s\" taken", bad[i]);
		ATF_CHECK_EQ(atomic_load_int(&fixture_setting),
		    PQ_VALUE_ON);
		ATF_CHECK(strstr(console, "invalid value") != NULL);
	}
}

/*
 * A NUL in the middle of a write: the write is not a word, and nothing
 * after the NUL may be ignored.  "on" followed by a NUL and more bytes is
 * not "on".
 */
ATF_TC_WITHOUT_HEAD(sysctl_embedded_nul_is_refused);
ATF_TC_BODY(sysctl_embedded_nul_is_refused, tc)
{
	static const char with_nul[] = "on\0junk";
	static const char leading[] = "\0on";
	static const char double_nul[] = "on\0\0";
	struct fake_req f;

	state_reset();
	ATF_CHECK_EQ(write_with(fixture_knob_sysctl, with_nul,
	    sizeof(with_nul) - 1, 0, &f), EINVAL);
	ATF_CHECK_EQ(atomic_load_int(&fixture_setting),
	    PQ_VALUE_AUTO);
	ATF_CHECK_EQ(write_with(fixture_knob_sysctl, leading,
	    sizeof(leading) - 1, 0, &f), EINVAL);
	ATF_CHECK_EQ(write_with(fixture_knob_sysctl, double_nul,
	    sizeof(double_nul) - 1, 0, &f), EINVAL);
}

/*
 * The word is read through SYSCTL_IN, and a read that fails is an error:
 * at the length of a word, and at the length that is too long; nothing is
 * stored and nothing is said.
 */
ATF_TC_WITHOUT_HEAD(sysctl_a_failed_copy_in_is_an_error);
ATF_TC_BODY(sysctl_a_failed_copy_in_is_an_error, tc)
{
	static const size_t lens[] = { 1, 2, WORD_LIMIT, WORD_LIMIT + 1,
	    LONGEST_WORD };
	struct fake_req f;
	char word[LONGEST_WORD];
	struct weird_guard g;
	u_int i;
	int error;

	memset(word, 'o', sizeof(word));
	for (i = 0; i < nitems(lens); i++) {
		state_reset();
		atomic_store_int(&fixture_setting,
		    PQ_VALUE_ON);
		weird_guard_alloc(&g, lens[i]);
		memcpy(g.ptr, word, lens[i]);
		fake_init(&f);
		f.fail_in = 1;
		f.req.newptr = g.ptr;
		f.req.newlen = lens[i];
		error = fixture_knob_sysctl(NULL, NULL, 0, &f.req);
		weird_guard_free(&g);
		ATF_CHECK_EQ(error, EINVAL);
		ATF_CHECK_EQ(atomic_load_int(&fixture_setting),
		    PQ_VALUE_ON);
		ATF_CHECK_STREQ(console, "");
	}
}

/* A request that starts part way in: only the rest of it is the word. */
ATF_TC_WITHOUT_HEAD(sysctl_the_word_starts_at_the_index);
ATF_TC_BODY(sysctl_the_word_starts_at_the_index, tc)
{
	struct fake_req f;

	state_reset();
	ATF_CHECK_EQ(write_with(fixture_knob_sysctl, "xxon", 4, 2,
	    &f), 0);
	ATF_CHECK_EQ(atomic_load_int(&fixture_setting),
	    PQ_VALUE_ON);
	/* Everything already read: nothing left, the empty word. */
	ATF_CHECK_EQ(write_with(fixture_knob_sysctl, "on", 2, 2,
	    &f), EINVAL);
	ATF_CHECK(strstr(console, "invalid value \"\"") != NULL);
}

/* Junk of every kind: accepted exactly when it is a word of the table. */
ATF_TC_WITHOUT_HEAD(sysctl_random_junk);
ATF_TC_BODY(sysctl_random_junk, tc)
{
	char junk[JUNK_LENGTH + 1];
	struct fake_req f;
	size_t len, j;
	int value, known, error, before;
	u_int i;

	weird_seed(30);
	for (i = 0; i < RANDOM_CASES; i++) {
		state_reset();
		len = weird_below(JUNK_LENGTH + 1);
		/* Bytes with no NUL: those are the embedded NUL tests. */
		for (j = 0; j < len; j++)
			junk[j] = (char)(1 + weird_below(WEIRD_BYTE_VALUES - 1));
		/* Sometimes a word with its case and its neighbours mixed. */
		if ((i & 3) == 0) {
			static const char *const w[] = { "auto", "off", "on" };
			const char *pick = w[weird_below(nitems(w))];

			len = strlen(pick);
			memcpy(junk, pick, len);
			for (j = 0; j < len; j++)
				if (weird_below(2) != 0)
					junk[j] &= ~CASE_BIT;
			if (weird_below(4) == 0 && len > 1)
				junk[weird_below((uint32_t)len)] ^= 1;
		}
		before = (int)weird_below(3) - 1;
		atomic_store_int(&fixture_setting, before);
		error = write_with(fixture_knob_sysctl, junk, len, 0,
		    &f);
		known = reference_known(junk, len, &value);
		ATF_CHECK_MSG(error == (known ? 0 : EINVAL), "seed 0x%jx "
		    "case %u len %zu: error %d", (uintmax_t)weird_seed_used, i,
		    len, error);
		ATF_CHECK_EQ(atomic_load_int(&fixture_setting),
		    known ? value : before);
		ATF_CHECK_EQ(f.overread, 0);
		ATF_CHECK_EQ(console[0] != '\0', !known);
	}
}

/* Reading a string: the text and its NUL, exactly. */
ATF_TC_WITHOUT_HEAD(sysctl_string_buffer_boundary);
ATF_TC_BODY(sysctl_string_buffer_boundary, tc)
{
	struct fake_req f;
	size_t len;

	fake_init(&f);
	for (len = 0; len <= sizeof("hello"); len++) {
		fake_init(&f);
		f.req.oldlen = len;
		ATF_CHECK_EQ(platform_string_sysctl(NULL, NULL, 0, &f.req,
		    "hello"), len >= sizeof("hello") ? 0 : ENOMEM);
	}
	fake_init(&f);
	ATF_CHECK_EQ(platform_string_sysctl(NULL, NULL, 0, &f.req, ""), 0);
	ATF_CHECK_EQ(f.req.oldidx, 1);
	ATF_CHECK_EQ(f.out[0], '\0');
}

/*
 * A request that is not a write has no word: a read is refused without a
 * word on the console and without reading anything, and a write whose index
 * is past its end has nothing left, as one whose index is at its end does:
 * the empty word is refused and said.
 */
ATF_TC_WITHOUT_HEAD(sysctl_a_request_without_a_word);
ATF_TC_BODY(sysctl_a_request_without_a_word, tc)
{
	struct fake_req f;

	state_reset();
	fake_init(&f);
	ATF_CHECK_EQ(fixture_knob_sysctl(NULL, NULL, 0, &f.req), EINVAL);
	ATF_CHECK_STREQ(console, "");
	ATF_CHECK_EQ(f.bytes_in, 0);
	ATF_CHECK_EQ(atomic_load_int(&fixture_setting), PQ_VALUE_AUTO);

	/* An index past the end is nothing left, not a huge length. */
	fake_init(&f);
	f.req.newptr = "on";
	f.req.newlen = 2;
	f.req.newidx = 3;
	ATF_CHECK_EQ(fixture_knob_sysctl(NULL, NULL, 0, &f.req), EINVAL);
	ATF_CHECK(strstr(console, "invalid value \"\"") != NULL);
	ATF_CHECK_EQ(f.bytes_in, 0);
	ATF_CHECK_EQ(f.overread, 0);
	ATF_CHECK_EQ(atomic_load_int(&fixture_setting), PQ_VALUE_AUTO);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, sysctl_word_every_length);
	ATF_TP_ADD_TC(tp, sysctl_words_are_stored);
	ATF_TP_ADD_TC(tp, sysctl_near_misses_are_refused);
	ATF_TP_ADD_TC(tp, sysctl_embedded_nul_is_refused);
	ATF_TP_ADD_TC(tp, sysctl_a_failed_copy_in_is_an_error);
	ATF_TP_ADD_TC(tp, sysctl_the_word_starts_at_the_index);
	ATF_TP_ADD_TC(tp, sysctl_random_junk);
	ATF_TP_ADD_TC(tp, sysctl_string_buffer_boundary);
	ATF_TP_ADD_TC(tp, sysctl_a_request_without_a_word);
	return (atf_no_error());
}
