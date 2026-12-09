/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the registration of a platform with the Device mappings
 * (pcie_device_mappings.h).  The platforms here are made up: each registers
 * itself the way a platform file does, and nothing of the generic code is
 * edited for it.
 */

#include <sys/param.h>

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <atf-c.h>

#include "pcie_device_mappings.h"

/* What each made-up machine answers when it is asked. */
static enum arm64_pcie_detect first_answer;
static enum arm64_pcie_detect second_answer;
static u_int first_asked;
static u_int second_asked;

/* The words in which the made-up platforms say that they cannot tell. */
#define	FIRST_CANNOT_TELL	"cannot read the first made-up table"
#define	SECOND_CANNOT_TELL	"cannot read the second made-up table"

static struct arm64_pcie_detection
first_detect(void)
{
	struct arm64_pcie_detection d = { first_answer, NULL };

	first_asked++;
	if (first_answer == ARM64_PCIE_DETECT_UNKNOWN)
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

static const struct arm64_pcie_platform first_platform = {
	.name = "First Made-up Machine",
	.detect = first_detect,
};
ARM64_PCIE_PLATFORM(first_platform);

static const struct arm64_pcie_platform second_platform = {
	.name = "Second Made-up Machine",
	.detect = second_detect,
};
ARM64_PCIE_PLATFORM(second_platform);

static void
machines(enum arm64_pcie_detect first, enum arm64_pcie_detect second)
{

	first_answer = first;
	second_answer = second;
	first_asked = 0;
	second_asked = 0;
}

/* The answers of the made-up machines, spelled for the cases below. */
#define	HERE	ARM64_PCIE_DETECT_YES
#define	NOT	ARM64_PCIE_DETECT_NO
#define	UNSURE	ARM64_PCIE_DETECT_UNKNOWN

/* A platform that registers itself is found, with no edit of the policy. */
ATF_TC_WITHOUT_HEAD(registered_platform_is_found);
ATF_TC_BODY(registered_platform_is_found, tc)
{
	const struct arm64_pcie_platform *p;

	machines(HERE, NOT);
	p = arm64_pcie_platform_detect(NULL);
	ATF_REQUIRE(p != NULL);
	ATF_CHECK_STREQ(p->name, "First Made-up Machine");
}

/* A second platform is found as well: the first does not shadow it. */
ATF_TC_WITHOUT_HEAD(second_platform_is_found);
ATF_TC_BODY(second_platform_is_found, tc)
{
	const struct arm64_pcie_platform *p;

	machines(NOT, HERE);
	p = arm64_pcie_platform_detect(NULL);
	ATF_REQUIRE(p != NULL);
	ATF_CHECK_STREQ(p->name, "Second Made-up Machine");
}

/* A machine that no platform claims is none, and every platform was asked. */
ATF_TC_WITHOUT_HEAD(no_platform_claims_the_machine);
ATF_TC_BODY(no_platform_claims_the_machine, tc)
{

	machines(NOT, NOT);
	ATF_CHECK(arm64_pcie_platform_detect(NULL) == NULL);
	ATF_CHECK_EQ(first_asked, 1U);
	ATF_CHECK_EQ(second_asked, 1U);
}

/*
 * When two platforms claim a machine, the first one asked is the answer and
 * the other is not asked: the order of a linker set is not fixed.
 */
ATF_TC_WITHOUT_HEAD(two_claims_give_one_answer);
ATF_TC_BODY(two_claims_give_one_answer, tc)
{
	const struct arm64_pcie_platform *p;

	machines(HERE, HERE);
	p = arm64_pcie_platform_detect(NULL);
	ATF_REQUIRE(p != NULL);
	ATF_CHECK_EQ(first_asked + second_asked, 1U);
	ATF_CHECK((p == &first_platform && first_asked == 1U) ||
	    (p == &second_platform && second_asked == 1U));
}

/* A platform is asked once per detection: its answer is not cached. */
ATF_TC_WITHOUT_HEAD(platform_is_asked_every_time);
ATF_TC_BODY(platform_is_asked_every_time, tc)
{

	machines(NOT, NOT);
	(void)arm64_pcie_platform_detect(NULL);
	first_answer = HERE;
	ATF_CHECK(arm64_pcie_platform_detect(NULL) != NULL);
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
	const char *reason;

	machines(UNSURE, NOT);
	reason = "not set";
	ATF_CHECK(arm64_pcie_platform_detect(&reason) == NULL);
	ATF_CHECK_STREQ(reason, FIRST_CANNOT_TELL);
	/* The other platform's reason is the one given when it is the one. */
	machines(NOT, UNSURE);
	ATF_CHECK(arm64_pcie_platform_detect(&reason) == NULL);
	ATF_CHECK_STREQ(reason, SECOND_CANNOT_TELL);
	/* Where several cannot tell, one reason is given, not a mixture. */
	machines(UNSURE, UNSURE);
	ATF_CHECK(arm64_pcie_platform_detect(&reason) == NULL);
	ATF_CHECK(strcmp(reason, FIRST_CANNOT_TELL) == 0 ||
	    strcmp(reason, SECOND_CANNOT_TELL) == 0);
	ATF_CHECK_EQ(first_asked, 1U);
	ATF_CHECK_EQ(second_asked, 1U);
}

/* No reason is given when every platform could tell, or one claims it. */
ATF_TC_WITHOUT_HEAD(no_reason_when_the_machine_is_known);
ATF_TC_BODY(no_reason_when_the_machine_is_known, tc)
{
	const char *reason;

	machines(NOT, NOT);
	reason = "not set";
	ATF_CHECK(arm64_pcie_platform_detect(&reason) == NULL);
	ATF_CHECK(reason == NULL);
	/* A platform that claims the machine outweighs one that cannot tell. */
	machines(UNSURE, HERE);
	reason = "not set";
	ATF_CHECK(arm64_pcie_platform_detect(&reason) == &second_platform);
	ATF_CHECK(reason == NULL);
	machines(HERE, UNSURE);
	reason = "not set";
	ATF_CHECK(arm64_pcie_platform_detect(&reason) == &first_platform);
	ATF_CHECK(reason == NULL);
}

/*
 * The console line of a machine that cannot be told carries the reason and
 * names no platform: it is for a machine not known to be one.
 */
ATF_TC_WITHOUT_HEAD(unreadable_line_names_no_platform);
ATF_TC_BODY(unreadable_line_names_no_platform, tc)
{
	const char *reason;
	char line[256];

	machines(UNSURE, NOT);
	ATF_REQUIRE(arm64_pcie_platform_detect(&reason) == NULL);
	snprintf(line, sizeof(line), ARM64_PCIE_UNKNOWN_FMT, reason);
	ATF_CHECK(strstr(line, FIRST_CANNOT_TELL) != NULL);
	ATF_CHECK(strstr(line, first_platform.name) == NULL);
	ATF_CHECK(strstr(line, second_platform.name) == NULL);
	ATF_CHECK(strstr(line, ARM64_PCIE_MAPPINGS_DOC) != NULL);
	/* The way out is on the line: the tunable that forces them on. */
	ATF_CHECK(strstr(line, ARM64_PCIE_ENABLE_TUNABLE) != NULL);
	ATF_CHECK(line[strlen(line) - 1] == '\n');
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, registered_platform_is_found);
	ATF_TP_ADD_TC(tp, second_platform_is_found);
	ATF_TP_ADD_TC(tp, no_platform_claims_the_machine);
	ATF_TP_ADD_TC(tp, two_claims_give_one_answer);
	ATF_TP_ADD_TC(tp, platform_is_asked_every_time);
	ATF_TP_ADD_TC(tp, platform_carries_name);
	ATF_TP_ADD_TC(tp, unreadable_machine_gives_the_reason);
	ATF_TP_ADD_TC(tp, no_reason_when_the_machine_is_known);
	ATF_TP_ADD_TC(tp, unreadable_line_names_no_platform);
	return (atf_no_error());
}
