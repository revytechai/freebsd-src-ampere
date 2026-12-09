/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for what the registered platforms say of the machine and of the
 * windows of a host bridge (pcie_platform.h).  The platforms here are made
 * up: each registers itself the way a platform file does, and nothing of the
 * framework is edited for it.
 */

#include <sys/param.h>

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <atf-c.h>

#include "pcie_device_mappings.h"

/* A value that is none of the enumerations of the registration. */
#define	ARM64_PCIE_NOT_A_VALUE	99

/* What each made-up machine answers when it is asked. */
static enum arm64_pcie_detect first_answer;
static enum arm64_pcie_detect second_answer;
static enum arm64_pcie_detect third_answer;
static bool first_gives_no_reason;
static u_int first_asked;
static u_int second_asked;
static u_int third_asked;

/* The words in which the made-up platforms say that they cannot tell. */
#define	FIRST_CANNOT_TELL	"cannot read the first made-up table"
#define	SECOND_CANNOT_TELL	"cannot read the second made-up table"
#define	THIRD_CANNOT_TELL	"cannot read the third made-up table"

static struct arm64_pcie_detection
first_detect(void)
{
	struct arm64_pcie_detection d = { first_answer, NULL };

	first_asked++;
	if (first_answer == ARM64_PCIE_DETECT_UNKNOWN &&
	    !first_gives_no_reason)
		d.reason = FIRST_CANNOT_TELL;
	return (d);
}

static struct arm64_pcie_detection
second_detect(void)
{
	struct arm64_pcie_detection d = { second_answer, NULL };

	second_asked++;
	if (second_answer == ARM64_PCIE_DETECT_UNKNOWN)
		d.reason = SECOND_CANNOT_TELL;
	return (d);
}

static struct arm64_pcie_detection
third_detect(void)
{
	struct arm64_pcie_detection d = { third_answer, NULL };

	third_asked++;
	if (third_answer == ARM64_PCIE_DETECT_UNKNOWN)
		d.reason = THIRD_CANNOT_TELL;
	return (d);
}

/* Two platforms that need Device mappings, and one that needs none. */
static const struct arm64_pcie_platform first_platform = {
	.name = "First Made-up Machine",
	.detect = first_detect,
	.props = { .windows = ARM64_PCIE_WINDOWS_DEVICE },
};
ARM64_PCIE_PLATFORM(first_platform);

static const struct arm64_pcie_platform second_platform = {
	.name = "Second Made-up Machine",
	.detect = second_detect,
	.props = { .windows = ARM64_PCIE_WINDOWS_DEVICE },
};
ARM64_PCIE_PLATFORM(second_platform);

/* Reads configuration as it needs, maps its windows as asked: no mappings. */
static const struct arm64_pcie_platform third_platform = {
	.name = "Third Made-up Machine",
	.detect = third_detect,
	.props = { .ecam_read = PCIE_ECAM_MODE_ALIGNED_DWORD,
	    .windows = ARM64_PCIE_WINDOWS_AS_ASKED },
};
ARM64_PCIE_PLATFORM(third_platform);

static void
machines(enum arm64_pcie_detect first, enum arm64_pcie_detect second,
    enum arm64_pcie_detect third)
{

	first_answer = first;
	second_answer = second;
	third_answer = third;
	first_asked = 0;
	second_asked = 0;
	third_asked = 0;
}

/* The answers of the made-up machines, spelled for the cases below. */
#define	HERE	ARM64_PCIE_DETECT_YES
#define	NOT	ARM64_PCIE_DETECT_NO
#define	UNSURE	ARM64_PCIE_DETECT_UNKNOWN

/* A platform that registers itself is found, with no edit of the policy. */
ATF_TC_WITHOUT_HEAD(registered_platform_is_found);
ATF_TC_BODY(registered_platform_is_found, tc)
{
	struct arm64_pcie_machine m;

	machines(HERE, NOT, NOT);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 1U);
	ATF_REQUIRE(m.first_claim != NULL);
	ATF_CHECK_STREQ(m.first_claim, "First Made-up Machine");
	machines(NOT, HERE, NOT);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 1U);
	ATF_CHECK_STREQ(m.first_claim, "Second Made-up Machine");
}

/* A machine that no platform claims is none, and every platform was asked. */
ATF_TC_WITHOUT_HEAD(no_platform_claims_the_machine);
ATF_TC_BODY(no_platform_claims_the_machine, tc)
{
	struct arm64_pcie_machine m;

	machines(NOT, NOT, NOT);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 0U);
	ATF_CHECK(m.first_claim == NULL);
	ATF_CHECK(m.cannot_tell == NULL);
	ATF_CHECK_EQ(first_asked, 1U);
	ATF_CHECK_EQ(second_asked, 1U);
	ATF_CHECK_EQ(third_asked, 1U);
}

/*
 * Where two platforms claim a machine, both are asked and both are counted;
 * the first one named is one of them: the order of a linker set is not fixed.
 */
ATF_TC_WITHOUT_HEAD(two_claims_are_both_counted);
ATF_TC_BODY(two_claims_are_both_counted, tc)
{
	struct arm64_pcie_machine m;

	machines(HERE, HERE, NOT);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 2U);
	ATF_CHECK_EQ(first_asked, 1U);
	ATF_CHECK_EQ(second_asked, 1U);
	ATF_CHECK(strcmp(m.first_claim, first_platform.name) == 0 ||
	    strcmp(m.first_claim, second_platform.name) == 0);
}

/* A platform that says yes and declares no Device mappings claims nothing. */
ATF_TC_WITHOUT_HEAD(yes_without_device_mappings_claims_nothing);
ATF_TC_BODY(yes_without_device_mappings_claims_nothing, tc)
{
	struct arm64_pcie_machine m;

	machines(NOT, NOT, HERE);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 0U);
	ATF_CHECK(m.first_claim == NULL);
	ATF_CHECK(m.cannot_tell == NULL);
	/* Next to one that does claim it, it is not counted. */
	machines(HERE, NOT, HERE);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 1U);
	ATF_CHECK_STREQ(m.first_claim, first_platform.name);
}

/* A platform is asked once per scan: its answer is not cached. */
ATF_TC_WITHOUT_HEAD(platform_is_asked_every_time);
ATF_TC_BODY(platform_is_asked_every_time, tc)
{
	struct arm64_pcie_machine m;

	machines(NOT, NOT, NOT);
	(void)arm64_pcie_machine_scan();
	first_answer = HERE;
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 1U);
	ATF_CHECK_EQ(first_asked, 2U);
}

/* The name: the console lines are made of it. */
ATF_TC_WITHOUT_HEAD(platform_carries_name);
ATF_TC_BODY(platform_carries_name, tc)
{

	ATF_CHECK(strlen(first_platform.name) > 0);
	ATF_CHECK(first_platform.detect != NULL);
}

/*
 * A platform that cannot tell gives its reason, and the machine is not taken
 * for the platform's: the generic code is handed the words to print.
 */
ATF_TC_WITHOUT_HEAD(unreadable_machine_gives_the_reason);
ATF_TC_BODY(unreadable_machine_gives_the_reason, tc)
{
	struct arm64_pcie_machine m;

	machines(UNSURE, NOT, NOT);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 0U);
	ATF_CHECK_STREQ(m.cannot_tell, FIRST_CANNOT_TELL);
	/* The other platforms' reasons are the ones given when they are. */
	machines(NOT, UNSURE, NOT);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_STREQ(m.cannot_tell, SECOND_CANNOT_TELL);
	machines(NOT, NOT, UNSURE);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_STREQ(m.cannot_tell, THIRD_CANNOT_TELL);
	/* Where several cannot tell, one reason is given, not a mixture. */
	machines(UNSURE, UNSURE, UNSURE);
	m = arm64_pcie_machine_scan();
	ATF_CHECK(strcmp(m.cannot_tell, FIRST_CANNOT_TELL) == 0 ||
	    strcmp(m.cannot_tell, SECOND_CANNOT_TELL) == 0 ||
	    strcmp(m.cannot_tell, THIRD_CANNOT_TELL) == 0);
	ATF_CHECK_EQ(first_asked, 1U);
	ATF_CHECK_EQ(second_asked, 1U);
	ATF_CHECK_EQ(third_asked, 1U);
}

/*
 * A platform that cannot tell and gives no reason is still told: the policy
 * puts words of its own where the platform gave none.
 */
ATF_TC_WITHOUT_HEAD(cannot_tell_without_a_reason_is_still_told);
ATF_TC_BODY(cannot_tell_without_a_reason_is_still_told, tc)
{
	struct arm64_pcie_machine m;

	first_gives_no_reason = true;
	machines(UNSURE, NOT, NOT);
	m = arm64_pcie_machine_scan();
	ATF_REQUIRE(m.cannot_tell != NULL);
	ATF_CHECK_STREQ(m.cannot_tell, ARM64_PCIE_NO_REASON);
	first_gives_no_reason = false;
}

/* No reason is given when every platform could tell, or one claims it. */
ATF_TC_WITHOUT_HEAD(no_reason_when_the_machine_is_known);
ATF_TC_BODY(no_reason_when_the_machine_is_known, tc)
{
	struct arm64_pcie_machine m;

	machines(NOT, NOT, NOT);
	m = arm64_pcie_machine_scan();
	ATF_CHECK(m.cannot_tell == NULL);
	/* A platform that claims the machine outweighs one that cannot tell. */
	machines(UNSURE, HERE, UNSURE);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 1U);
	ATF_CHECK_STREQ(m.first_claim, second_platform.name);
	ATF_CHECK(m.cannot_tell == NULL);
	machines(HERE, UNSURE, NOT);
	m = arm64_pcie_machine_scan();
	ATF_CHECK_STREQ(m.first_claim, first_platform.name);
	ATF_CHECK(m.cannot_tell == NULL);
}

/*
 * The console line of a machine that cannot be told carries the reason and
 * names no platform: it is for a machine not known to be one.
 */
ATF_TC_WITHOUT_HEAD(unreadable_line_names_no_platform);
ATF_TC_BODY(unreadable_line_names_no_platform, tc)
{
	struct arm64_pcie_machine m;
	char line[256];

	machines(UNSURE, NOT, NOT);
	m = arm64_pcie_machine_scan();
	ATF_REQUIRE(m.cannot_tell != NULL);
	snprintf(line, sizeof(line), ARM64_PCIE_UNKNOWN_FMT, m.cannot_tell);
	ATF_CHECK(strstr(line, FIRST_CANNOT_TELL) != NULL);
	ATF_CHECK(strstr(line, first_platform.name) == NULL);
	ATF_CHECK(strstr(line, second_platform.name) == NULL);
	ATF_CHECK(strstr(line, ARM64_PCIE_PLATFORM_DOC) != NULL);
	/* The way out is on the line: the tunable and its word. */
	ATF_CHECK(strstr(line, ARM64_PCIE_ENABLE_TUNABLE "=\"on\"") != NULL);
	ATF_CHECK(line[strlen(line) - 1] == '\n');
}

/* A word that is not on the list: what becomes of it, and the way out. */
ATF_TC_WITHOUT_HEAD(unknown_word_line_says_the_cost_and_the_way_out);
ATF_TC_BODY(unknown_word_line_says_the_cost_and_the_way_out, tc)
{
	char line[320];

	snprintf(line, sizeof(line), ARM64_PCIE_UNKNOWN_WORD_FMT, "1",
	    ARM64_PCIE_ENABLE_VALUES);
	ATF_CHECK(strstr(line, "=\"1\"") != NULL);
	ATF_CHECK(strstr(line, "taken for auto") != NULL);
	ATF_CHECK(strstr(line, "only where a platform claims") != NULL);
	ATF_CHECK(strstr(line, "to force them on set") != NULL);
	ATF_CHECK(strstr(line, "=\"on\" in /boot/loader.conf") != NULL);
	ATF_CHECK(strstr(line, ARM64_PCIE_PLATFORM_DOC) != NULL);
	ATF_CHECK(line[strlen(line) - 1] == '\n');
}

/* The line of an "off" that is refused names the platform and the way out. */
ATF_TC_WITHOUT_HEAD(refused_line_names_the_platform_and_the_way_out);
ATF_TC_BODY(refused_line_names_the_platform_and_the_way_out, tc)
{
	char line[320];

	snprintf(line, sizeof(line), ARM64_PCIE_REFUSED_FMT,
	    first_platform.name);
	ATF_CHECK(strstr(line, first_platform.name) != NULL);
	ATF_CHECK(strstr(line, ARM64_PCIE_ENABLE_TUNABLE "=\"off\"") != NULL);
	ATF_CHECK(strstr(line, "remove the setting or use \"auto\"") != NULL);
	ATF_CHECK(strstr(line, ARM64_PCIE_PLATFORM_DOC) != NULL);
	ATF_CHECK(line[strlen(line) - 1] == '\n');
}

/* The words of the window property, and the list that shows them. */
ATF_TC_WITHOUT_HEAD(windows_words_are_listed);
ATF_TC_BODY(windows_words_are_listed, tc)
{
	char list[64];

	snprintf(list, sizeof(list), "%s %s",
	    arm64_pcie_windows_word(ARM64_PCIE_WINDOWS_AS_ASKED),
	    arm64_pcie_windows_word(ARM64_PCIE_WINDOWS_DEVICE));
	ATF_CHECK_STREQ(ARM64_PCIE_WINDOWS_VALUES, list);
	ATF_CHECK_STREQ(arm64_pcie_windows_word(
	    (enum arm64_pcie_windows)ARM64_PCIE_NOT_A_VALUE), "invalid");
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, registered_platform_is_found);
	ATF_TP_ADD_TC(tp, no_platform_claims_the_machine);
	ATF_TP_ADD_TC(tp, two_claims_are_both_counted);
	ATF_TP_ADD_TC(tp, yes_without_device_mappings_claims_nothing);
	ATF_TP_ADD_TC(tp, platform_is_asked_every_time);
	ATF_TP_ADD_TC(tp, platform_carries_name);
	ATF_TP_ADD_TC(tp, unreadable_machine_gives_the_reason);
	ATF_TP_ADD_TC(tp, cannot_tell_without_a_reason_is_still_told);
	ATF_TP_ADD_TC(tp, no_reason_when_the_machine_is_known);
	ATF_TP_ADD_TC(tp, unreadable_line_names_no_platform);
	ATF_TP_ADD_TC(tp, unknown_word_line_says_the_cost_and_the_way_out);
	ATF_TP_ADD_TC(tp, refused_line_names_the_platform_and_the_way_out);
	ATF_TP_ADD_TC(tp, windows_words_are_listed);
	return (atf_no_error());
}
