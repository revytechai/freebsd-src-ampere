/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests of the sysctl handlers of the knobs of the memory domain (the forced
 * device mappings and the alignment fault fixup), run on the code of the
 * kernel: extract_kernel.sh takes the functions out of
 * sys/dev/platform_quirks/domain_memory.c, pq_knob.c and
 * sys/arm64/arm64/align_fixup_sysctl.c, whole, and this file supplies what
 * they stand on (a sysctl request that can be read and written from here,
 * the console, and the state of the registry as the case wants it).
 */

#include <sys/param.h>

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <sys/platform_quirks.h>

#include "sysctl_fake.h"

#define	RANDOM_CASES		20000
#define	WORD_LIMIT		31
#define	LONGEST_WORD		70
#define	JUNK_LENGTH		48
#define	QUIRK_COMBINATIONS	8
#define	NONSENSE_SETTING	42
#define	CASE_BIT		0x20

/* The state of the registry that the handlers read, as the case sets it. */
static unsigned int test_decided_flags;
static unsigned int test_peek_flags;

unsigned int platform_quirk_decided_flags(void);
unsigned int platform_quirk_flags(void);
int platform_pcie_mappings_peek(void);
int platform_string_sysctl(SYSCTL_HANDLER_ARGS, const char *value);
int platform_knob_word(SYSCTL_HANDLER_ARGS, const struct platform_knob *k,
    struct platform_knob_words *w, int *value);
int platform_pcie_mappings_active_from_decided_flags(void);
int arm64_align_fixup_active(void);

/* The code of the kernel. */
#define	printf	console_printf
#include "memory_extract.inc"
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

static const char *
setting_word(int setting)
{
	const char *name;

	name = platform_value_name(platform_pcie_mappings_values, setting);
	return (name != NULL ? name : "?");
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

/* The state of the fixup as the handlers see it, for one case. */
static int
fixup_refused_by_reference(unsigned int flags, int mappings_setting)
{

	return ((flags & PQ_ALIGN_FIXUP) != 0 ||
	    platform_pcie_mappings_active_in(mappings_setting,
	    flags & PQ_PCIE_DEVICE_MAPPINGS));
}

/*
 * The loader tunable that the platform refuses is said on the console, once,
 * in the one case: "off" set and the quirk decided.  "refused" says, from
 * the reference, whether the decided flags refuse "off".
 */
static void
check_off_is_said(int *setting, void (*check)(void *),
    int (*refused)(unsigned int flags))
{
	static const int settings[] = { PQ_VALUE_AUTO, PQ_VALUE_OFF,
	    PQ_VALUE_ON, NONSENSE_SETTING };
	u_int s, f;

	for (s = 0; s < nitems(settings); s++)
		for (f = 0; f < QUIRK_COMBINATIONS; f++) {
			state_reset();
			test_decided_flags = f;
			atomic_store_int(setting, settings[s]);
			check(NULL);
			ATF_CHECK_EQ(console[0] != '\0',
			    settings[s] == PQ_VALUE_OFF && refused(f));
		}
}

static int
mappings_refused(unsigned int flags)
{

	return ((flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
}

static int
fixup_refused(unsigned int flags)
{

	return (fixup_refused_by_reference(flags, PQ_VALUE_AUTO));
}

/* The loader tunable of the mappings that the platform refuses is said once. */
ATF_TC_WITHOUT_HEAD(sysctl_mappings_off_is_said_when_refused);
ATF_TC_BODY(sysctl_mappings_off_is_said_when_refused, tc)
{

	check_off_is_said(&platform_pcie_mappings_setting,
	    platform_pcie_mappings_check, mappings_refused);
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

	check_off_is_said(&arm64_align_fixup_setting,
	    arm64_align_fixup_check, fixup_refused);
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

	ATF_TP_ADD_TC(tp, sysctl_mappings_read);
	ATF_TP_ADD_TC(tp, sysctl_mappings_off_is_said_when_refused);
	ATF_TP_ADD_TC(tp, sysctl_fixup_off_is_busy_while_required);
	ATF_TP_ADD_TC(tp, sysctl_fixup_read_and_active);
	ATF_TP_ADD_TC(tp, sysctl_fixup_required_and_why);
	ATF_TP_ADD_TC(tp, sysctl_fixup_off_is_said_when_refused);
	ATF_TP_ADD_TC(tp, sysctl_active_is_a_word);
	return (atf_no_error());
}
