/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the words of hw.pci.device_mappings.enable: the list of the
 * accepted ones, a word that is not on it, and what the boot says
 * (pcie_device_mappings.h).
 */

#include <sys/param.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <atf-c.h>

#include <dev/pci/pcie_device_mappings.h>

/* One accepted value and the word that names it, as the list spells them. */
static const struct {
	enum pcie_enable	value;
	const char		*word;
} accepted[] = {
	{ .value = PCIE_ENABLE_AUTO, .word = "auto" },
	{ .value = PCIE_ENABLE_OFF, .word = "off" },
	{ .value = PCIE_ENABLE_ON, .word = "on" },
};

/* Every accepted word is read as its value, and is known. */
ATF_TC_WITHOUT_HEAD(accepted_words_are_known);
ATF_TC_BODY(accepted_words_are_known, tc)
{
	size_t i;
	bool known;

	for (i = 0; i < nitems(accepted); i++) {
		known = false;
		ATF_CHECK_EQ_MSG(pcie_enable_parse(accepted[i].word,
		    &known), accepted[i].value, "%s", accepted[i].word);
		ATF_CHECK_MSG(known, "%s is not known", accepted[i].word);
		ATF_CHECK_STREQ(pcie_enable_word(accepted[i].value),
		    accepted[i].word);
	}
}

/* No word at all, the tunable not set, is auto and is not a mistake. */
ATF_TC_WITHOUT_HEAD(no_word_is_auto);
ATF_TC_BODY(no_word_is_auto, tc)
{
	bool known = false;

	ATF_CHECK_EQ(pcie_enable_parse(NULL, &known),
	    PCIE_ENABLE_AUTO);
	ATF_CHECK(known);
	known = false;
	ATF_CHECK_EQ(pcie_enable_parse("", &known),
	    PCIE_ENABLE_AUTO);
	ATF_CHECK(known);
}

/* Nothing else is a word: numbers, other cases, near misses, long runs. */
ATF_TC_WITHOUT_HEAD(other_words_are_not_known);
ATF_TC_BODY(other_words_are_not_known, tc)
{
	static const char *const other[] = { "1", "0", "-1", "2", "ON", "Off",
	    "yes", "no", "true", "aut", "autox", "on ", " on", "o", "of",
	    "offf", "auto off", "auto,off" };
	char longest[PCIE_ENABLE_WORD_MAX * 4];
	size_t i;
	bool known;

	for (i = 0; i < nitems(other); i++) {
		known = true;
		ATF_CHECK_EQ_MSG(pcie_enable_parse(other[i], &known),
		    PCIE_ENABLE_AUTO, "\"%s\"", other[i]);
		ATF_CHECK_MSG(!known, "\"%s\" is known", other[i]);
	}
	/* A word as long as the room, or longer, is not a word. */
	memset(longest, 'a', sizeof(longest) - 1);
	longest[sizeof(longest) - 1] = '\0';
	known = true;
	ATF_CHECK_EQ(pcie_enable_parse(longest, &known),
	    PCIE_ENABLE_AUTO);
	ATF_CHECK(!known);
}

/* The list that the sysctl shows is exactly the words, in enum order. */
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
	ATF_CHECK_STREQ(PCIE_ENABLE_VALUES, list);
	/* Every word of the list fits the room that the knob has. */
	for (i = 0; i < nitems(accepted); i++)
		ATF_CHECK(strlen(accepted[i].word) <
		    PCIE_ENABLE_WORD_MAX);
}

/* A word that is not on the list is reported, and taken for auto. */
ATF_TC_WITHOUT_HEAD(unknown_word_is_reported);
ATF_TC_BODY(unknown_word_is_reported, tc)
{
	struct pcie_resolved r;
	int detected;

	for (detected = 0; detected < 2; detected++) {
		r = pcie_device_mappings_resolve(detected != 0,
		    PCIE_ENABLE_AUTO, false);
		ATF_CHECK(r.unknown);
		ATF_CHECK_EQ(r.active, detected != 0);
		ATF_CHECK(!r.refused);
		/* The knob reads back as auto, the word in effect. */
		ATF_CHECK_EQ(r.enable, PCIE_ENABLE_AUTO);
		ATF_CHECK_STREQ(pcie_enable_word(r.enable), "auto");
	}
}

/* Off that is refused leaves the mappings on: the knob reads on. */
ATF_TC_WITHOUT_HEAD(refused_off_is_written_back_as_on);
ATF_TC_BODY(refused_off_is_written_back_as_on, tc)
{
	struct pcie_resolved r;

	r = pcie_device_mappings_resolve(true, PCIE_ENABLE_OFF,
	    true);
	ATF_REQUIRE(r.refused && r.active);
	ATF_CHECK_EQ(r.enable, PCIE_ENABLE_ON);
	ATF_CHECK_STREQ(pcie_enable_word(r.enable), "on");
	/* Where nothing claims the machine, off is off. */
	r = pcie_device_mappings_resolve(false, PCIE_ENABLE_OFF,
	    true);
	ATF_CHECK(!r.refused && !r.active);
	ATF_CHECK_EQ(r.enable, PCIE_ENABLE_OFF);
}

/* A word that is on the list is written back as it is, and not reported. */
ATF_TC_WITHOUT_HEAD(known_word_is_written_back_as_it_is);
ATF_TC_BODY(known_word_is_written_back_as_it_is, tc)
{
	struct pcie_resolved r;
	size_t i;
	int detected;

	for (detected = 0; detected < 2; detected++)
		for (i = 0; i < nitems(accepted); i++) {
			r = pcie_device_mappings_resolve(detected != 0,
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
	struct pcie_resolved r;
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
				r = pcie_device_mappings_resolve(
				    claimed != 0, accepted[i].value,
				    known != 0);
				say = pcie_say(&r, claimed != 0,
				    cannot_tell != 0);
				ATF_CHECK_MSG(!(
				    say & PCIE_SAY_CANNOT_TELL &&
				    say & (PCIE_SAY_FORCED_ON |
				    PCIE_SAY_PLATFORM_ON)),
				    "word %s claimed %d cannot tell %d: "
				    "stays off and is on", accepted[i].word,
				    claimed, cannot_tell);
				ATF_CHECK_EQ(!!(say &
				    PCIE_SAY_CANNOT_TELL),
				    cannot_tell && !r.active);
				ATF_CHECK_EQ(!!(say & PCIE_SAY_FORCED_ON),
				    !claimed &&
				    accepted[i].value == PCIE_ENABLE_ON);
				ATF_CHECK_EQ(!!(say &
				    PCIE_SAY_PLATFORM_ON), claimed);
				ATF_CHECK_EQ(!!(say &
				    PCIE_SAY_REFUSED), r.refused);
				ATF_CHECK_EQ(!!(say &
				    PCIE_SAY_UNKNOWN_VALUE), !known);
			}
}

/* The case that was said twice: cannot tell, with the knob at on. */
ATF_TC_WITHOUT_HEAD(console_cannot_tell_forced_on_says_one_line);
ATF_TC_BODY(console_cannot_tell_forced_on_says_one_line, tc)
{
	struct pcie_resolved r;

	r = pcie_device_mappings_resolve(false, PCIE_ENABLE_ON,
	    true);
	ATF_CHECK_EQ(pcie_say(&r, false, true),
	    (u_int)PCIE_SAY_FORCED_ON);
	r = pcie_device_mappings_resolve(false, PCIE_ENABLE_AUTO,
	    true);
	ATF_CHECK_EQ(pcie_say(&r, false, true),
	    (u_int)PCIE_SAY_CANNOT_TELL);
	r = pcie_device_mappings_resolve(false, PCIE_ENABLE_OFF,
	    true);
	ATF_CHECK_EQ(pcie_say(&r, false, true),
	    (u_int)PCIE_SAY_CANNOT_TELL);
	/* Nothing to say of a machine that nothing claims or doubts. */
	r = pcie_device_mappings_resolve(false, PCIE_ENABLE_AUTO,
	    true);
	ATF_CHECK_EQ(pcie_say(&r, false, false),
	    (u_int)PCIE_SAY_NONE);
}

/*
 * The knob moved from machdep.pcie_device_mappings.enable to
 * hw.pci.device_mappings.enable: the new name is read, and the old one only
 * where the new one is not set, so that a loader.conf of the old kind is not
 * a setting that is silently lost.
 */
ATF_TC_WITHOUT_HEAD(old_tunable_is_read_where_the_new_is_unset);
ATF_TC_BODY(old_tunable_is_read_where_the_new_is_unset, tc)
{
	bool used_old = false;

	ATF_CHECK_STREQ(pcie_enable_pick("", "on", &used_old), "on");
	ATF_CHECK(used_old);
	ATF_CHECK_STREQ(pcie_enable_pick(NULL, "off", &used_old), "off");
	ATF_CHECK(used_old);
}

ATF_TC_WITHOUT_HEAD(new_tunable_wins_over_the_old);
ATF_TC_BODY(new_tunable_wins_over_the_old, tc)
{
	bool used_old = true;

	ATF_CHECK_STREQ(pcie_enable_pick("auto", "on", &used_old), "auto");
	ATF_CHECK(!used_old);
	ATF_CHECK_STREQ(pcie_enable_pick("on", "", &used_old), "on");
	ATF_CHECK(!used_old);
}

ATF_TC_WITHOUT_HEAD(neither_tunable_is_no_word);
ATF_TC_BODY(neither_tunable_is_no_word, tc)
{
	bool used_old = true, known = false;

	ATF_CHECK_STREQ(pcie_enable_pick("", "", &used_old), "");
	ATF_CHECK(!used_old);
	ATF_CHECK_STREQ(pcie_enable_pick(NULL, NULL, &used_old), "");
	ATF_CHECK(!used_old);
	ATF_CHECK_EQ(pcie_enable_parse(pcie_enable_pick(NULL, NULL,
	    &used_old), &known), PCIE_ENABLE_AUTO);
	ATF_CHECK(known);
}

/* The old name is named in the line that says it was used, and so is the new. */
ATF_TC_WITHOUT_HEAD(old_tunable_line_names_both_names);
ATF_TC_BODY(old_tunable_line_names_both_names, tc)
{

	ATF_CHECK(strstr(PCIE_OLD_TUNABLE_FMT, PCIE_ENABLE_TUNABLE_OLD) !=
	    NULL);
	ATF_CHECK(strstr(PCIE_OLD_TUNABLE_FMT, PCIE_ENABLE_TUNABLE) != NULL);
	ATF_CHECK(strcmp(PCIE_ENABLE_TUNABLE_OLD, PCIE_ENABLE_TUNABLE) != 0);
}

/*
 * The line that the platform's claim prints says that kernel alignment faults
 * are emulated only where the architecture has the attribute that is
 * emulated: a table in which the bulk attribute is the Device one has none.
 */
ATF_TC_WITHOUT_HEAD(platform_line_claims_emulation_only_where_there_is_one);
ATF_TC_BODY(platform_line_claims_emulation_only_where_there_is_one, tc)
{
	static const struct pcie_attrs emulating = { .uncacheable = 1,
	    .write_combining = 2, .write_back = 3, .device = 4,
	    .device_bulk = 5, .device_np = 6 };
	static const struct pcie_attrs collapsed = { .uncacheable = 1,
	    .write_combining = 2, .write_back = 3, .device = 1,
	    .device_bulk = 1, .device_np = 1 };

	ATF_CHECK(strstr(pcie_platform_on_fmt(&emulating), "emulated") !=
	    NULL);
	ATF_CHECK(strstr(pcie_platform_on_fmt(&collapsed), "emulated") ==
	    NULL);
	/* Both lines name the platform and how many claim the machine. */
	ATF_CHECK(strstr(pcie_platform_on_fmt(&collapsed), "%s") != NULL);
	ATF_CHECK(strstr(pcie_platform_on_fmt(&collapsed), "%u") != NULL);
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
	ATF_TP_ADD_TC(tp, old_tunable_is_read_where_the_new_is_unset);
	ATF_TP_ADD_TC(tp, new_tunable_wins_over_the_old);
	ATF_TP_ADD_TC(tp, neither_tunable_is_no_word);
	ATF_TP_ADD_TC(tp, old_tunable_line_names_both_names);
	ATF_TP_ADD_TC(tp, platform_line_claims_emulation_only_where_there_is_one);
	return (atf_no_error());
}
