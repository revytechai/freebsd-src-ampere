/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests of the sysctl handlers of the knobs of the registry, run on the
 * code of the kernel: extract_kernel.sh takes the functions out of
 * sys/arm64/arm64/platform_quirks.c and sys/arm64/arm64/align_fixup.c,
 * whole, and this file supplies what they stand on (a sysctl request that
 * can be read and written from here, the console, and the state of the
 * registry as the case wants it).
 *
 * The words that go into the knobs are junk, empty, too long, mixed case
 * and embedded NUL; the state around them is every combination of the
 * quirks that the platform can have.
 */

#include <sys/param.h>

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <sys/platform_quirks.h>

#include "weird_common.h"

#define	RANDOM_CASES		20000
#define	WORD_LIMIT		31
#define	LONGEST_WORD		70
#define	JUNK_LENGTH		48
#define	CONSOLE_SIZE		4096
#define	OUT_SIZE		256
#define	QUIRK_COMBINATIONS	8
#define	NONSENSE_SETTING	42
#define	CASE_BIT		0x20

/*
 * The sysctl request of the kernel, as <sys/sysctl.h> defines it for the
 * kernel only.
 */
struct sysctl_oid;
struct thread;
struct sysctl_req {
	struct thread	*td;
	int		 lock;
	void		*oldptr;
	size_t		 oldlen;
	size_t		 oldidx;
	int		(*oldfunc)(struct sysctl_req *, const void *, size_t);
	const void	*newptr;
	size_t		 newlen;
	size_t		 newidx;
	int		(*newfunc)(struct sysctl_req *, void *, size_t);
	size_t		 validlen;
	int		 flags;
};

#define	SYSCTL_HANDLER_ARGS struct sysctl_oid *oidp __unused,		\
	void *arg1 __unused, intmax_t arg2 __unused,			\
	struct sysctl_req *req
int sysctl_handle_string(SYSCTL_HANDLER_ARGS);
int sysctl_handle_int(SYSCTL_HANDLER_ARGS);

#define	SYSCTL_IN(r, p, l)	((r)->newfunc)((r), (p), (l))
#define	SYSCTL_OUT(r, p, l)	((r)->oldfunc)((r), (p), (l))

#define	atomic_load_int(p)	__atomic_load_n((p), __ATOMIC_RELAXED)
#define	atomic_store_int(p, v)	__atomic_store_n((p), (v), __ATOMIC_RELAXED)

/* The console: what the kernel would print. */
static char console[CONSOLE_SIZE];

static int
console_printf(const char *fmt, ...)
{
	va_list ap;
	size_t used;
	int n;

	used = strlen(console);
	va_start(ap, fmt);
	n = vsnprintf(console + used, sizeof(console) - used, fmt, ap);
	va_end(ap);
	return (n);
}

/* The state of the registry that the handlers read, as the case sets it. */
static unsigned int test_decided_flags;
static unsigned int test_peek_flags;

unsigned int platform_quirk_decided_flags(void);
unsigned int platform_quirk_flags(void);
int platform_pcie_mappings_peek(void);

/* The code of the kernel. */
#define	printf	console_printf
#include "sysctl_extract.inc"
#undef printf

unsigned int
platform_quirk_decided_flags(void)
{

	return (test_decided_flags);
}

unsigned int
platform_quirk_flags(void)
{

	return (test_peek_flags);
}

int
platform_pcie_mappings_peek(void)
{

	return (platform_pcie_mappings_active_in(
	    atomic_load_int(&platform_pcie_mappings_setting),
	    test_peek_flags));
}

/* A request that can be read from and written to from here. */
struct fake_req {
	struct sysctl_req	req;		/* first: the handlers get this */
	int			fail_in;	/* SYSCTL_IN fails */
	int			overread;	/* SYSCTL_IN read past newlen */
	size_t			bytes_in;
	char			out[OUT_SIZE];
};

static int
fake_in(struct sysctl_req *req, void *p, size_t l)
{
	struct fake_req *f = (struct fake_req *)req;

	if (f->fail_in)
		return (EFAULT);
	if (req->newidx > req->newlen || l > req->newlen - req->newidx) {
		f->overread++;
		return (EFAULT);
	}
	memcpy(p, (const char *)req->newptr + req->newidx, l);
	req->newidx += l;
	f->bytes_in += l;
	return (0);
}

static int
fake_out(struct sysctl_req *req, const void *p, size_t l)
{
	struct fake_req *f = (struct fake_req *)req;

	if (l > req->oldlen - req->oldidx)
		return (ENOMEM);
	memcpy(f->out + req->oldidx, p, l);
	req->oldidx += l;
	return (0);
}

static void
fake_init(struct fake_req *f)
{

	memset(f, 0, sizeof(*f));
	f->req.oldfunc = fake_out;
	f->req.newfunc = fake_in;
	f->req.oldptr = f->out;
	f->req.oldlen = sizeof(f->out);
}

int
sysctl_handle_string(SYSCTL_HANDLER_ARGS)
{

	(void)oidp;
	(void)arg2;
	return (SYSCTL_OUT(req, arg1, strlen(arg1) + 1));
}

int
sysctl_handle_int(SYSCTL_HANDLER_ARGS)
{

	(void)oidp;
	(void)arg1;
	(void)arg2;
	(void)req;
	return (0);
}

/* The state before a case: nothing decided, both knobs automatic. */
static void
state_reset(void)
{

	console[0] = '\0';
	test_decided_flags = PQ_QUIRK_NONE;
	test_peek_flags = PQ_QUIRK_NONE;
	atomic_store_int(&platform_pcie_mappings_setting, PQ_VALUE_AUTO);
	atomic_store_int(&arm64_align_fixup_setting, PQ_VALUE_AUTO);
}

/*
 * A write of "len" bytes starting at "bytes" through a handler, the
 * request built so that the bytes end at an unreadable page: the handler
 * may read nothing past what it was given.
 */
typedef int (*handler_t)(SYSCTL_HANDLER_ARGS);

static int
write_with(handler_t h, const void *bytes, size_t len, size_t idx,
    struct fake_req *f)
{
	struct weird_guard g;
	int error;

	weird_guard_alloc(&g, len == 0 ? 1 : len);
	memcpy(g.ptr, bytes, len);
	fake_init(f);
	f->req.newptr = g.ptr;
	f->req.newlen = len;
	f->req.newidx = idx;
	error = h(NULL, NULL, 0, &f->req);
	weird_guard_free(&g);
	return (error);
}

static int
write_str(handler_t h, const char *word)
{
	struct fake_req f;

	return (write_with(h, word, strlen(word), 0, &f));
}

static int
read_with(handler_t h, size_t oldlen, struct fake_req *f)
{

	fake_init(f);
	f->req.oldlen = oldlen;
	return (h(NULL, NULL, 0, &f->req));
}

static const char *
setting_word(int setting)
{
	const char *name;

	name = platform_value_name(platform_pcie_mappings_values, setting);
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
		error = write_with(platform_pcie_mappings_sysctl, word, len, 0,
		    &f);
		ATF_CHECK_EQ(error, EINVAL);
		ATF_CHECK_EQ(f.overread, 0);
		ATF_CHECK_EQ(atomic_load_int(&platform_pcie_mappings_setting),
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
		atomic_store_int(&platform_pcie_mappings_setting,
		    NONSENSE_SETTING);
		expect = strncasecmp(words[i], "auto", 4) == 0 ?
		    PQ_VALUE_AUTO : strncasecmp(words[i], "off", 3) == 0 ?
		    PQ_VALUE_OFF : PQ_VALUE_ON;
		ATF_CHECK_EQ(write_str(platform_pcie_mappings_sysctl,
		    words[i]), 0);
		ATF_CHECK_EQ(atomic_load_int(&platform_pcie_mappings_setting),
		    expect);
		ATF_CHECK_STREQ(console, "");
		/* A write that carries its NUL is the same word. */
		atomic_store_int(&platform_pcie_mappings_setting,
		    NONSENSE_SETTING);
		memcpy(terminated, words[i], strlen(words[i]) + 1);
		ATF_CHECK_EQ(write_with(platform_pcie_mappings_sysctl,
		    terminated, strlen(words[i]) + 1, 0,
		    &(struct fake_req){ 0 }), 0);
		ATF_CHECK_EQ(atomic_load_int(&platform_pcie_mappings_setting),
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
		atomic_store_int(&platform_pcie_mappings_setting,
		    PQ_VALUE_ON);
		ATF_CHECK_MSG(write_str(platform_pcie_mappings_sysctl,
		    bad[i]) == EINVAL, "\"%s\" taken", bad[i]);
		ATF_CHECK_EQ(atomic_load_int(&platform_pcie_mappings_setting),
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
	ATF_CHECK_EQ(write_with(platform_pcie_mappings_sysctl, with_nul,
	    sizeof(with_nul) - 1, 0, &f), EINVAL);
	ATF_CHECK_EQ(atomic_load_int(&platform_pcie_mappings_setting),
	    PQ_VALUE_AUTO);
	ATF_CHECK_EQ(write_with(platform_pcie_mappings_sysctl, leading,
	    sizeof(leading) - 1, 0, &f), EINVAL);
	ATF_CHECK_EQ(write_with(platform_pcie_mappings_sysctl, double_nul,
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
		atomic_store_int(&platform_pcie_mappings_setting,
		    PQ_VALUE_ON);
		weird_guard_alloc(&g, lens[i]);
		memcpy(g.ptr, word, lens[i]);
		fake_init(&f);
		f.fail_in = 1;
		f.req.newptr = g.ptr;
		f.req.newlen = lens[i];
		error = platform_pcie_mappings_sysctl(NULL, NULL, 0, &f.req);
		weird_guard_free(&g);
		ATF_CHECK_EQ(error, EINVAL);
		ATF_CHECK_EQ(atomic_load_int(&platform_pcie_mappings_setting),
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
	ATF_CHECK_EQ(write_with(platform_pcie_mappings_sysctl, "xxon", 4, 2,
	    &f), 0);
	ATF_CHECK_EQ(atomic_load_int(&platform_pcie_mappings_setting),
	    PQ_VALUE_ON);
	/* Everything already read: nothing left, the empty word. */
	ATF_CHECK_EQ(write_with(platform_pcie_mappings_sysctl, "on", 2, 2,
	    &f), EINVAL);
	ATF_CHECK(strstr(console, "invalid value \"\"") != NULL);
}

/* Junk of every kind against a reference: accepted exactly when it is a word. */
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
		atomic_store_int(&platform_pcie_mappings_setting, before);
		error = write_with(platform_pcie_mappings_sysctl, junk, len, 0,
		    &f);
		known = reference_known(junk, len, &value);
		ATF_CHECK_MSG(error == (known ? 0 : EINVAL), "seed 0x%jx "
		    "case %u len %zu: error %d", (uintmax_t)weird_seed_used, i,
		    len, error);
		ATF_CHECK_EQ(atomic_load_int(&platform_pcie_mappings_setting),
		    known ? value : before);
		ATF_CHECK_EQ(f.overread, 0);
		ATF_CHECK_EQ(console[0] != '\0', !known);
	}
}

/*
 * The read of the knob of the mappings: the word in effect, "auto" for a
 * setting that is none of the words, "auto" for an "off" that the platform
 * refuses; and a buffer too small is an error.
 */
ATF_TC_WITHOUT_HEAD(sysctl_mappings_read);
ATF_TC_BODY(sysctl_mappings_read, tc)
{
	static const int settings[] = { PQ_VALUE_AUTO, PQ_VALUE_OFF,
	    PQ_VALUE_ON, NONSENSE_SETTING, -NONSENSE_SETTING, INT32_MAX,
	    INT32_MIN };
	struct fake_req f;
	const char *expect;
	u_int s, p;

	for (s = 0; s < nitems(settings); s++)
		for (p = 0; p < 2; p++) {
			state_reset();
			test_peek_flags = p != 0 ? PQ_PCIE_DEVICE_MAPPINGS : 0;
			atomic_store_int(&platform_pcie_mappings_setting,
			    settings[s]);
			ATF_CHECK_EQ(read_with(platform_pcie_mappings_sysctl,
			    OUT_SIZE, &f), 0);
			expect = setting_word(settings[s]);
			if (strcmp(expect, "?") == 0 || (settings[s] ==
			    PQ_VALUE_OFF && p != 0))
				expect = "auto";
			ATF_CHECK_STREQ(f.out, expect);
			/* The buffer is exactly the word and its NUL. */
			ATF_CHECK_EQ(read_with(platform_pcie_mappings_sysctl,
			    strlen(expect) + 1, &f), 0);
			ATF_CHECK_EQ(read_with(platform_pcie_mappings_sysctl,
			    strlen(expect), &f), ENOMEM);
			ATF_CHECK_EQ(read_with(platform_pcie_mappings_sysctl,
			    0, &f), ENOMEM);
			/* A read does not change the setting. */
			ATF_CHECK_EQ(atomic_load_int(
			    &platform_pcie_mappings_setting), settings[s]);
		}
	state_reset();
	ATF_CHECK_EQ(read_with(platform_pcie_mappings_values_sysctl, OUT_SIZE,
	    &f), 0);
	ATF_CHECK_STREQ(f.out, "auto off on");
	ATF_CHECK_EQ(read_with(platform_pcie_mappings_values_sysctl,
	    sizeof("auto off on"), &f), 0);
	ATF_CHECK_EQ(read_with(platform_pcie_mappings_values_sysctl,
	    sizeof("auto off on") - 1, &f), ENOMEM);
	ATF_CHECK_EQ(read_with(arm64_align_fixup_values_sysctl, OUT_SIZE, &f),
	    0);
	ATF_CHECK_STREQ(f.out, "auto off on");
}

/*
 * The loader tunable of the mappings that the platform refuses: said on
 * the console, once, in the one case: "off" set and the quirk decided.
 */
ATF_TC_WITHOUT_HEAD(sysctl_mappings_off_is_said_when_refused);
ATF_TC_BODY(sysctl_mappings_off_is_said_when_refused, tc)
{
	static const int settings[] = { PQ_VALUE_AUTO, PQ_VALUE_OFF,
	    PQ_VALUE_ON, NONSENSE_SETTING };
	u_int s, f;

	for (s = 0; s < nitems(settings); s++)
		for (f = 0; f < QUIRK_COMBINATIONS; f++) {
			state_reset();
			test_decided_flags = f;
			atomic_store_int(&platform_pcie_mappings_setting,
			    settings[s]);
			platform_pcie_mappings_check(NULL);
			ATF_CHECK_EQ(console[0] != '\0',
			    settings[s] == PQ_VALUE_OFF &&
			    (f & PQ_PCIE_DEVICE_MAPPINGS) != 0);
		}
}

/* The state of the fixup as the handlers see it, for one case. */
static int
fixup_refused_by_reference(unsigned int flags, int mappings_setting)
{

	return ((flags & PQ_ALIGN_FIXUP) != 0 ||
	    platform_pcie_mappings_active_in(mappings_setting,
	    flags & PQ_PCIE_DEVICE_MAPPINGS));
}

/*
 * "off" for the fixup, in every state of the platform and of the knob of
 * the mappings, from every setting the fixup can be in: refused with EBUSY
 * exactly when the fixup is required, the setting then stays what it was,
 * and the console says why; every other write is stored.
 */
ATF_TC_WITHOUT_HEAD(sysctl_fixup_off_is_busy_while_required);
ATF_TC_BODY(sysctl_fixup_off_is_busy_while_required, tc)
{
	static const int mappings[] = { PQ_VALUE_AUTO, PQ_VALUE_OFF,
	    PQ_VALUE_ON, NONSENSE_SETTING };
	static const char *const words[] = { "auto", "off", "on", "OFF" };
	static const int before[] = { PQ_VALUE_AUTO, PQ_VALUE_ON,
	    PQ_VALUE_OFF };
	u_int f, m, w, b;
	int error, refuses, off, stored;
	const char *why;

	for (f = 0; f < QUIRK_COMBINATIONS; f++)
	for (m = 0; m < nitems(mappings); m++)
	for (w = 0; w < nitems(words); w++)
	for (b = 0; b < nitems(before); b++) {
		state_reset();
		test_decided_flags = f;
		atomic_store_int(&platform_pcie_mappings_setting,
		    mappings[m]);
		atomic_store_int(&arm64_align_fixup_setting, before[b]);
		off = strcasecmp(words[w], "off") == 0;
		refuses = off && fixup_refused_by_reference(f, mappings[m]);
		error = write_str(arm64_align_fixup_sysctl, words[w]);
		ATF_CHECK_MSG(error == (refuses ? EBUSY : 0), "flags %u "
		    "mappings %d word %s: %d", f, mappings[m], words[w],
		    error);
		stored = atomic_load_int(&arm64_align_fixup_setting);
		if (refuses) {
			ATF_CHECK_EQ(stored, before[b]);
			why = (f & PQ_ALIGN_FIXUP) != 0 ?
			    "this platform needs the alignment fault fixup" :
			    "the forced device mappings are in effect";
			ATF_CHECK_MSG(strstr(console, "cannot be turned off") !=
			    NULL && strstr(console, why) != NULL,
			    "flags %u: %s", f, console);
			/* One line, whatever the reason. */
			ATF_CHECK_EQ(strchr(console, '\n') + 1,
			    console + strlen(console));
		} else {
			ATF_CHECK_EQ(stored, off ? PQ_VALUE_OFF :
			    strcasecmp(words[w], "on") == 0 ? PQ_VALUE_ON :
			    PQ_VALUE_AUTO);
			ATF_CHECK_STREQ(console, "");
		}
	}
}

/*
 * The fixup knob reads back the way the mappings knob does: the word, "auto"
 * for a setting that is none, "auto" for an "off" that cannot take effect;
 * and the state in effect follows the platform.
 */
ATF_TC_WITHOUT_HEAD(sysctl_fixup_read_and_active);
ATF_TC_BODY(sysctl_fixup_read_and_active, tc)
{
	static const int settings[] = { PQ_VALUE_AUTO, PQ_VALUE_OFF,
	    PQ_VALUE_ON, NONSENSE_SETTING, INT32_MIN };
	static const int mappings[] = { PQ_VALUE_AUTO, PQ_VALUE_ON,
	    PQ_VALUE_OFF };
	struct fake_req f;
	const char *expect;
	u_int s, p, m;
	int active;

	for (s = 0; s < nitems(settings); s++)
	for (p = 0; p < QUIRK_COMBINATIONS; p++)
	for (m = 0; m < nitems(mappings); m++) {
		state_reset();
		test_peek_flags = p;
		atomic_store_int(&platform_pcie_mappings_setting, mappings[m]);
		atomic_store_int(&arm64_align_fixup_setting, settings[s]);
		active = arm64_align_fixup_active();
		ATF_CHECK_EQ(active != 0, (p & PQ_ALIGN_FIXUP) != 0 ||
		    platform_pcie_mappings_active_in(mappings[m], p) ||
		    settings[s] == PQ_VALUE_ON);
		ATF_CHECK_EQ(read_with(arm64_align_fixup_sysctl, OUT_SIZE, &f),
		    0);
		expect = platform_value_name(platform_align_fixup_values,
		    settings[s]);
		if (expect == NULL || (settings[s] == PQ_VALUE_OFF && active))
			expect = "auto";
		ATF_CHECK_STREQ(f.out, expect);
	}
}

/*
 * What is required and why, from what has been decided only: nothing is
 * required before the decision, the quirk of the platform is a reason,
 * the forced mappings are another, and no reason is no phrase.
 */
ATF_TC_WITHOUT_HEAD(sysctl_fixup_required_and_why);
ATF_TC_BODY(sysctl_fixup_required_and_why, tc)
{
	static const int mappings[] = { PQ_VALUE_AUTO, PQ_VALUE_ON,
	    PQ_VALUE_OFF };
	const char *why;
	u_int f, m;
	int required;

	for (f = 0; f < QUIRK_COMBINATIONS; f++)
		for (m = 0; m < nitems(mappings); m++) {
			state_reset();
			test_decided_flags = f;
			/* What the fault path would see is not what counts. */
			test_peek_flags = ~f;
			atomic_store_int(&platform_pcie_mappings_setting,
			    mappings[m]);
			required = arm64_align_fixup_required() != 0;
			why = arm64_align_fixup_required_reason();
			ATF_CHECK_EQ(required, fixup_refused_by_reference(f,
			    mappings[m]));
			ATF_CHECK_EQ(why != NULL, required);
			if ((f & PQ_ALIGN_FIXUP) != 0)
				ATF_CHECK_STREQ(why, "this platform needs the "
				    "alignment fault fixup");
			else if (required)
				ATF_CHECK_STREQ(why, "the forced device "
				    "mappings are in effect");
		}
}

/* The loader tunable of the fixup that the platform refuses is said once. */
ATF_TC_WITHOUT_HEAD(sysctl_fixup_off_is_said_when_refused);
ATF_TC_BODY(sysctl_fixup_off_is_said_when_refused, tc)
{
	static const int settings[] = { PQ_VALUE_AUTO, PQ_VALUE_OFF,
	    PQ_VALUE_ON, NONSENSE_SETTING };
	u_int s, f;

	for (s = 0; s < nitems(settings); s++)
		for (f = 0; f < QUIRK_COMBINATIONS; f++) {
			state_reset();
			test_decided_flags = f;
			atomic_store_int(&arm64_align_fixup_setting,
			    settings[s]);
			arm64_align_fixup_check(NULL);
			ATF_CHECK_EQ(console[0] != '\0',
			    settings[s] == PQ_VALUE_OFF &&
			    fixup_refused_by_reference(f, PQ_VALUE_AUTO));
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
 * The "active" sysctls answer with a word, on or off, never a number: the
 * words of the value table of the knob, in effect now (a peek).
 */
ATF_TC_WITHOUT_HEAD(sysctl_active_is_a_word);
ATF_TC_BODY(sysctl_active_is_a_word, tc)
{
	struct fake_req f;

	state_reset();
	ATF_REQUIRE_EQ(read_with(platform_pcie_mappings_active_sysctl,
	    OUT_SIZE, &f), 0);
	ATF_CHECK_STREQ(f.out, "off");
	ATF_REQUIRE_EQ(read_with(arm64_align_fixup_active_sysctl, OUT_SIZE,
	    &f), 0);
	ATF_CHECK_STREQ(f.out, "off");

	/* The platform needs them: on. */
	test_decided_flags = PQ_SAFETY_FLAGS;
	test_peek_flags = PQ_SAFETY_FLAGS;
	ATF_REQUIRE_EQ(read_with(platform_pcie_mappings_active_sysctl,
	    OUT_SIZE, &f), 0);
	ATF_CHECK_STREQ(f.out, "on");
	ATF_REQUIRE_EQ(read_with(arm64_align_fixup_active_sysctl, OUT_SIZE,
	    &f), 0);
	ATF_CHECK_STREQ(f.out, "on");

	/* Asked for by the operator, on a platform that does not need it. */
	state_reset();
	atomic_store_int(&platform_pcie_mappings_setting, PQ_VALUE_ON);
	atomic_store_int(&arm64_align_fixup_setting, PQ_VALUE_ON);
	ATF_REQUIRE_EQ(read_with(platform_pcie_mappings_active_sysctl,
	    OUT_SIZE, &f), 0);
	ATF_CHECK_STREQ(f.out, "on");
	ATF_REQUIRE_EQ(read_with(arm64_align_fixup_active_sysctl, OUT_SIZE,
	    &f), 0);
	ATF_CHECK_STREQ(f.out, "on");

	/* The word and its terminator are what is written: no more. */
	ATF_CHECK_EQ(f.req.oldidx, strlen("on") + 1);
	/* A buffer one byte too small for the word is an error. */
	ATF_CHECK(read_with(platform_pcie_mappings_active_sysctl,
	    strlen("on"), &f) != 0);
	ATF_CHECK(read_with(arm64_align_fixup_active_sysctl, strlen("on"),
	    &f) != 0);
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
	ATF_TP_ADD_TC(tp, sysctl_mappings_read);
	ATF_TP_ADD_TC(tp, sysctl_mappings_off_is_said_when_refused);
	ATF_TP_ADD_TC(tp, sysctl_fixup_off_is_busy_while_required);
	ATF_TP_ADD_TC(tp, sysctl_fixup_read_and_active);
	ATF_TP_ADD_TC(tp, sysctl_fixup_required_and_why);
	ATF_TP_ADD_TC(tp, sysctl_fixup_off_is_said_when_refused);
	ATF_TP_ADD_TC(tp, sysctl_string_buffer_boundary);
	ATF_TP_ADD_TC(tp, sysctl_active_is_a_word);

	return (atf_no_error());
}
