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
#include <string.h>

#include <atf-c.h>

#include "pcie_device_platform.h"

/* What each made-up machine answers when it is asked. */
static bool first_is_here;
static bool second_is_here;
static u_int first_asked;
static u_int second_asked;

static bool
first_detect(void)
{

	first_asked++;
	return (first_is_here);
}

static bool
second_detect(void)
{

	second_asked++;
	return (second_is_here);
}

static const struct arm64_pcie_platform first_platform = {
	.name = "First Made-up Machine",
	.knob_doc = "first_machine(4) section 6",
	.detect = first_detect,
};
ARM64_PCIE_PLATFORM(first_platform);

static const struct arm64_pcie_platform second_platform = {
	.name = "Second Made-up Machine",
	.knob_doc = "second_machine(4) section 6",
	.detect = second_detect,
};
ARM64_PCIE_PLATFORM(second_platform);

static void
machines(bool first, bool second)
{

	first_is_here = first;
	second_is_here = second;
	first_asked = 0;
	second_asked = 0;
}

/* A platform that registers itself is found, with no edit of the policy. */
ATF_TC_WITHOUT_HEAD(registered_platform_is_found);
ATF_TC_BODY(registered_platform_is_found, tc)
{
	const struct arm64_pcie_platform *p;

	machines(true, false);
	p = arm64_pcie_platform_detect();
	ATF_REQUIRE(p != NULL);
	ATF_CHECK_STREQ(p->name, "First Made-up Machine");
	ATF_CHECK_STREQ(p->knob_doc, "first_machine(4) section 6");
}

/* A second platform is found as well: the first does not shadow it. */
ATF_TC_WITHOUT_HEAD(second_platform_is_found);
ATF_TC_BODY(second_platform_is_found, tc)
{
	const struct arm64_pcie_platform *p;

	machines(false, true);
	p = arm64_pcie_platform_detect();
	ATF_REQUIRE(p != NULL);
	ATF_CHECK_STREQ(p->name, "Second Made-up Machine");
}

/* A machine that no platform claims is none, and every platform was asked. */
ATF_TC_WITHOUT_HEAD(no_platform_claims_the_machine);
ATF_TC_BODY(no_platform_claims_the_machine, tc)
{

	machines(false, false);
	ATF_CHECK(arm64_pcie_platform_detect() == NULL);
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

	machines(true, true);
	p = arm64_pcie_platform_detect();
	ATF_REQUIRE(p != NULL);
	ATF_CHECK_EQ(first_asked + second_asked, 1U);
	ATF_CHECK((p == &first_platform && first_asked == 1U) ||
	    (p == &second_platform && second_asked == 1U));
}

/* A platform is asked once per detection: its answer is not cached. */
ATF_TC_WITHOUT_HEAD(platform_is_asked_every_time);
ATF_TC_BODY(platform_is_asked_every_time, tc)
{

	machines(false, false);
	(void)arm64_pcie_platform_detect();
	first_is_here = true;
	ATF_CHECK(arm64_pcie_platform_detect() != NULL);
	ATF_CHECK_EQ(first_asked, 2U);
}

/* The name and the place in the manual: the console lines are made of them. */
ATF_TC_WITHOUT_HEAD(platform_carries_name_and_place);
ATF_TC_BODY(platform_carries_name_and_place, tc)
{

	ATF_CHECK(strlen(first_platform.name) > 0);
	ATF_CHECK(strlen(first_platform.knob_doc) > 0);
	ATF_CHECK(first_platform.detect != NULL);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, registered_platform_is_found);
	ATF_TP_ADD_TC(tp, second_platform_is_found);
	ATF_TP_ADD_TC(tp, no_platform_claims_the_machine);
	ATF_TP_ADD_TC(tp, two_claims_give_one_answer);
	ATF_TP_ADD_TC(tp, platform_is_asked_every_time);
	ATF_TP_ADD_TC(tp, platform_carries_name_and_place);
	return (atf_no_error());
}
