/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the words of machdep.pcie_device_mappings.enable: the list of the
 * accepted ones, a word that is not on it, and what the boot says
 * (pcie_device_mappings.h).
 */

#include <sys/param.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <atf-c.h>

#include "pcie_device_mappings.h"

/* One accepted value and the word that names it, as the list spells them. */
static const struct {
	enum arm64_pcie_enable	value;
	const char		*word;
} accepted[] = {
	{ .value = ARM64_PCIE_ENABLE_AUTO, .word = "auto" },
	{ .value = ARM64_PCIE_ENABLE_OFF, .word = "off" },
	{ .value = ARM64_PCIE_ENABLE_ON, .word = "on" },
};

/* Every accepted word is read as its value, and is known. */
ATF_TC_WITHOUT_HEAD(accepted_words_are_known);
ATF_TC_BODY(accepted_words_are_known, tc)
{
	size_t i;
	bool known;

	for (i = 0; i < nitems(accepted); i++) {
		known = false;
		ATF_CHECK_EQ_MSG(arm64_pcie_enable_parse(accepted[i].word,
		    &known), accepted[i].value, "%s", accepted[i].word);
		ATF_CHECK_MSG(known, "%s is not known", accepted[i].word);
		ATF_CHECK_STREQ(arm64_pcie_enable_word(accepted[i].value),
		    accepted[i].word);
	}
}

/* No word at all, the tunable not set, is auto and is not a mistake. */
ATF_TC_WITHOUT_HEAD(no_word_is_auto);
ATF_TC_BODY(no_word_is_auto, tc)
{
	bool known = false;

	ATF_CHECK_EQ(arm64_pcie_enable_parse(NULL, &known),
	    ARM64_PCIE_ENABLE_AUTO);
	ATF_CHECK(known);
	known = false;
	ATF_CHECK_EQ(arm64_pcie_enable_parse("", &known),
	    ARM64_PCIE_ENABLE_AUTO);
	ATF_CHECK(known);
}

/* Nothing else is a word: numbers, other cases, near misses, long runs. */
ATF_TC_WITHOUT_HEAD(other_words_are_not_known);
ATF_TC_BODY(other_words_are_not_known, tc)
{
	static const char *const other[] = { "1", "0", "-1", "2", "ON", "Off",
	    "yes", "no", "true", "aut", "autox", "on ", " on", "o", "of",
	    "offf", "auto off", "auto,off" };
	char longest[ARM64_PCIE_ENABLE_WORD_MAX * 4];
	size_t i;
	bool known;

	for (i = 0; i < nitems(other); i++) {
		known = true;
		ATF_CHECK_EQ_MSG(arm64_pcie_enable_parse(other[i], &known),
		    ARM64_PCIE_ENABLE_AUTO, "\"%s\"", other[i]);
		ATF_CHECK_MSG(!known, "\"%s\" is known", other[i]);
	}
	/* A word as long as the room, or longer, is not a word. */
	memset(longest, 'a', sizeof(longest) - 1);
	longest[sizeof(longest) - 1] = '\0';
	known = true;
	ATF_CHECK_EQ(arm64_pcie_enable_parse(longest, &known),
	    ARM64_PCIE_ENABLE_AUTO);
	ATF_CHECK(!known);
}

/* The list that the sysctl shows is exactly the words, in the order of the enum. */
ATF_TC_WITHOUT_HEAD(values_list_is_exactly_the_words);
ATF_TC_BODY(values_list_is_exactly_the_words, tc)
{
	char list[64] = "";
	size_t i;

	for (i = 0; i < nitems(accepted); i++) {
		if (i > 0)
			strlcat(list, " ", sizeof(list));
		strlcat(list, accepted[i].word, sizeof(list));
	}
	ATF_CHECK_STREQ(ARM64_PCIE_ENABLE_VALUES, list);
	/* Every word of the list fits the room that the knob has. */
	for (i = 0; i < nitems(accepted); i++)
		ATF_CHECK(strlen(accepted[i].word) <
		    ARM64_PCIE_ENABLE_WORD_MAX);
}

/* A word that is not on the list is reported, and taken for auto. */
ATF_TC_WITHOUT_HEAD(unknown_word_is_reported);
ATF_TC_BODY(unknown_word_is_reported, tc)
{
	struct arm64_pcie_resolved r;
	int detected;

	for (detected = 0; detected < 2; detected++) {
		r = arm64_pcie_device_mappings_resolve(detected != 0,
		    ARM64_PCIE_ENABLE_AUTO, false);
		ATF_CHECK(r.unknown);
		ATF_CHECK_EQ(r.active, detected != 0);
		ATF_CHECK(!r.refused);
		/* The knob reads back as auto, the word in effect. */
		ATF_CHECK_EQ(r.enable, ARM64_PCIE_ENABLE_AUTO);
		ATF_CHECK_STREQ(arm64_pcie_enable_word(r.enable), "auto");
	}
}

/* Off that is refused leaves the mappings on: the knob reads on. */
ATF_TC_WITHOUT_HEAD(refused_off_is_written_back_as_on);
ATF_TC_BODY(refused_off_is_written_back_as_on, tc)
{
	struct arm64_pcie_resolved r;

	r = arm64_pcie_device_mappings_resolve(true, ARM64_PCIE_ENABLE_OFF,
	    true);
	ATF_REQUIRE(r.refused && r.active);
	ATF_CHECK_EQ(r.enable, ARM64_PCIE_ENABLE_ON);
	ATF_CHECK_STREQ(arm64_pcie_enable_word(r.enable), "on");
	/* Where nothing claims the machine, off is off. */
	r = arm64_pcie_device_mappings_resolve(false, ARM64_PCIE_ENABLE_OFF,
	    true);
	ATF_CHECK(!r.refused && !r.active);
	ATF_CHECK_EQ(r.enable, ARM64_PCIE_ENABLE_OFF);
}

/* A word that is on the list is written back as it is, and not reported. */
ATF_TC_WITHOUT_HEAD(known_word_is_written_back_as_it_is);
ATF_TC_BODY(known_word_is_written_back_as_it_is, tc)
{
	struct arm64_pcie_resolved r;
	size_t i;
	int detected;

	for (detected = 0; detected < 2; detected++)
		for (i = 0; i < nitems(accepted); i++) {
			r = arm64_pcie_device_mappings_resolve(detected != 0,
			    accepted[i].value, true);
			ATF_CHECK(!r.unknown);
			if (r.refused)
				continue;	/* has its own case above */
			ATF_CHECK_EQ(r.enable, accepted[i].value);
		}
}

/*
 * What the boot says, for every combination of the knob and the detection:
 * a platform that could not tell is told only where the mappings stay off, so
 * that the line "they stay off" and the line "forced on" never come together.
 */
ATF_TC_WITHOUT_HEAD(console_says_what_is_true);
ATF_TC_BODY(console_says_what_is_true, tc)
{
	struct arm64_pcie_resolved r;
	u_int say;
	size_t i;
	int claimed, cannot_tell, known;

	for (i = 0; i < nitems(accepted); i++)
		for (known = 0; known < 2; known++)
		for (claimed = 0; claimed < 2; claimed++)
			for (cannot_tell = 0; cannot_tell < 2; cannot_tell++) {
				/* A platform that claims it can tell. */
				if (claimed && cannot_tell)
					continue;
				r = arm64_pcie_device_mappings_resolve(
				    claimed != 0, accepted[i].value,
				    known != 0);
				say = arm64_pcie_say(&r, claimed != 0,
				    cannot_tell != 0);
				ATF_CHECK_MSG(!(say & ARM64_PCIE_SAY_CANNOT_TELL &&
				    say & (ARM64_PCIE_SAY_FORCED_ON |
				    ARM64_PCIE_SAY_PLATFORM_ON)),
				    "word %s claimed %d cannot tell %d: "
				    "stays off and is on", accepted[i].word,
				    claimed, cannot_tell);
				ATF_CHECK_EQ(!!(say &
				    ARM64_PCIE_SAY_CANNOT_TELL),
				    cannot_tell && !r.active);
				ATF_CHECK_EQ(!!(say & ARM64_PCIE_SAY_FORCED_ON),
				    !claimed &&
				    accepted[i].value == ARM64_PCIE_ENABLE_ON);
				ATF_CHECK_EQ(!!(say &
				    ARM64_PCIE_SAY_PLATFORM_ON), claimed);
				ATF_CHECK_EQ(!!(say &
				    ARM64_PCIE_SAY_REFUSED), r.refused);
				ATF_CHECK_EQ(!!(say &
				    ARM64_PCIE_SAY_UNKNOWN_VALUE), !known);
			}
}

/* The case that was said twice: cannot tell, with the knob at on. */
ATF_TC_WITHOUT_HEAD(console_cannot_tell_forced_on_says_one_line);
ATF_TC_BODY(console_cannot_tell_forced_on_says_one_line, tc)
{
	struct arm64_pcie_resolved r;

	r = arm64_pcie_device_mappings_resolve(false, ARM64_PCIE_ENABLE_ON,
	    true);
	ATF_CHECK_EQ(arm64_pcie_say(&r, false, true),
	    (u_int)ARM64_PCIE_SAY_FORCED_ON);
	r = arm64_pcie_device_mappings_resolve(false, ARM64_PCIE_ENABLE_AUTO,
	    true);
	ATF_CHECK_EQ(arm64_pcie_say(&r, false, true),
	    (u_int)ARM64_PCIE_SAY_CANNOT_TELL);
	r = arm64_pcie_device_mappings_resolve(false, ARM64_PCIE_ENABLE_OFF,
	    true);
	ATF_CHECK_EQ(arm64_pcie_say(&r, false, true),
	    (u_int)ARM64_PCIE_SAY_CANNOT_TELL);
	/* Nothing to say about a machine that nothing claims and nobody doubts. */
	r = arm64_pcie_device_mappings_resolve(false, ARM64_PCIE_ENABLE_AUTO,
	    true);
	ATF_CHECK_EQ(arm64_pcie_say(&r, false, false),
	    (u_int)ARM64_PCIE_SAY_NONE);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, accepted_words_are_known);
	ATF_TP_ADD_TC(tp, no_word_is_auto);
	ATF_TP_ADD_TC(tp, other_words_are_not_known);
	ATF_TP_ADD_TC(tp, values_list_is_exactly_the_words);
	ATF_TP_ADD_TC(tp, unknown_word_is_reported);
	ATF_TP_ADD_TC(tp, refused_off_is_written_back_as_on);
	ATF_TP_ADD_TC(tp, known_word_is_written_back_as_it_is);
	ATF_TP_ADD_TC(tp, console_says_what_is_true);
	ATF_TP_ADD_TC(tp, console_cannot_tell_forced_on_says_one_line);
	return (atf_no_error());
}
