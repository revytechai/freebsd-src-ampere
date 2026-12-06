/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the words of a knob: the value tables, what a word stands for,
 * the messages for a word that is not one, and the rule that the platform
 * wins.  The tables here are those of a knob of the tests; the knobs of the
 * domains are tested with the domains.
 */

#include <sys/param.h>

#include <string.h>

#include <sys/platform_quirks.h>

#include <atf-c.h>

#include "fixtures.h"

/*
 * The value table of a knob of the tests: the words that the knobs of the
 * kernel take, so that the helpers are tried on the words that they read.
 */
static const struct platform_value test_platform_values[] = {
	FIXTURE_KNOB_VALUES
};

ATF_TC_WITHOUT_HEAD(word_to_value);
ATF_TC_BODY(word_to_value, tc)
{
	int known, value;

	value = platform_value_setting(test_platform_values, "auto", &known);
	ATF_CHECK_EQ(known, 1);
	ATF_CHECK_EQ(value, PQ_VALUE_AUTO);

	value = platform_value_setting(test_platform_values, "on", &known);
	ATF_CHECK_EQ(known, 1);
	ATF_CHECK_EQ(value, PQ_VALUE_ON);

	value = platform_value_setting(test_platform_values, "off", &known);
	ATF_CHECK_EQ(known, 1);
	ATF_CHECK_EQ(value, PQ_VALUE_OFF);

	/* The words are the words: the case does not matter. */
	value = platform_value_setting(test_platform_values, "ON", &known);
	ATF_CHECK_EQ(known, 1);
	ATF_CHECK_EQ(value, PQ_VALUE_ON);
}

ATF_TC_WITHOUT_HEAD(unknown_word_is_not_used);
ATF_TC_BODY(unknown_word_is_not_used, tc)
{
	int known, value;

	/* A word that is not in the table is never used raw. */
	value = platform_value_setting(test_platform_values, "yes", &known);
	ATF_CHECK_EQ(known, 0);
	ATF_CHECK_EQ(value, PQ_VALUE_AUTO);

	/* A number is not a value either. */
	value = platform_value_setting(test_platform_values, "1", &known);
	ATF_CHECK_EQ(known, 0);
	ATF_CHECK_EQ(value, PQ_VALUE_AUTO);

	/* No word at all. */
	value = platform_value_setting(test_platform_values, NULL, &known);
	ATF_CHECK_EQ(known, 0);
	ATF_CHECK_EQ(value, PQ_VALUE_AUTO);
}

ATF_TC_WITHOUT_HEAD(value_to_word);
ATF_TC_BODY(value_to_word, tc)
{

	ATF_CHECK_STREQ(platform_value_name(test_platform_values,
	    PQ_VALUE_AUTO), "auto");
	ATF_CHECK_STREQ(platform_value_name(test_platform_values, PQ_VALUE_ON),
	    "on");
	ATF_CHECK_STREQ(platform_value_name(test_platform_values, PQ_VALUE_OFF),
	    "off");
	/* A value that is not in the table has no name. */
	ATF_CHECK_EQ(platform_value_name(test_platform_values, 42), NULL);
}

ATF_TC_WITHOUT_HEAD(values_list);
ATF_TC_BODY(values_list, tc)
{
	char buf[64];

	platform_value_list(test_platform_values, buf, sizeof(buf));
	ATF_CHECK_STREQ(buf, "auto off on");
}

/*
 * The rule of a knob: the platform wins.  Where a quirk is in effect,
 * "off" is refused, because the quirk is what keeps a fault from
 * happening.
 */
ATF_TC_WITHOUT_HEAD(the_platform_wins);
ATF_TC_BODY(the_platform_wins, tc)
{

	/* The platform needs nothing: the setting decides. */
	ATF_CHECK_EQ(platform_knob_active(PQ_VALUE_AUTO, PQ_QUIRK_NONE,
	    PQ_PCIE_DEVICE_MAPPINGS), 0);
	ATF_CHECK_EQ(platform_knob_active(PQ_VALUE_ON, PQ_QUIRK_NONE,
	    PQ_PCIE_DEVICE_MAPPINGS), 1);
	ATF_CHECK_EQ(platform_knob_active(PQ_VALUE_OFF, PQ_QUIRK_NONE,
	    PQ_PCIE_DEVICE_MAPPINGS), 0);

	/* The platform needs the quirk: it is in effect, whatever the
	 * setting says. */
	ATF_CHECK_EQ(platform_knob_active(PQ_VALUE_AUTO,
	    PQ_PCIE_DEVICE_MAPPINGS, PQ_PCIE_DEVICE_MAPPINGS), 1);
	ATF_CHECK_EQ(platform_knob_active(PQ_VALUE_ON,
	    PQ_PCIE_DEVICE_MAPPINGS, PQ_PCIE_DEVICE_MAPPINGS), 1);
	ATF_CHECK_EQ(platform_knob_active(PQ_VALUE_OFF,
	    PQ_PCIE_DEVICE_MAPPINGS, PQ_PCIE_DEVICE_MAPPINGS), 1);

	/* Only "off" is refused, and only where the platform needs it. */
	ATF_CHECK_EQ(platform_knob_off_refused(PQ_VALUE_OFF,
	    PQ_PCIE_DEVICE_MAPPINGS, PQ_PCIE_DEVICE_MAPPINGS), 1);
	ATF_CHECK_EQ(platform_knob_off_refused(PQ_VALUE_AUTO,
	    PQ_PCIE_DEVICE_MAPPINGS, PQ_PCIE_DEVICE_MAPPINGS), 0);
	ATF_CHECK_EQ(platform_knob_off_refused(PQ_VALUE_ON,
	    PQ_PCIE_DEVICE_MAPPINGS, PQ_PCIE_DEVICE_MAPPINGS), 0);
	ATF_CHECK_EQ(platform_knob_off_refused(PQ_VALUE_OFF, PQ_QUIRK_NONE,
	    PQ_PCIE_DEVICE_MAPPINGS), 0);

	/* A knob that covers two quirks is in effect when either is. */
	ATF_CHECK_EQ(platform_knob_active(PQ_VALUE_OFF, PQ_ALIGN_FIXUP,
	    PQ_ALIGN_FIXUP | PQ_PCIE_DEVICE_MAPPINGS), 1);
	ATF_CHECK_EQ(platform_knob_active(PQ_VALUE_OFF,
	    PQ_PCIE_DEVICE_MAPPINGS, PQ_ALIGN_FIXUP |
	    PQ_PCIE_DEVICE_MAPPINGS), 1);
}

/*
 * The message for a value that is not in the table: it says what was
 * asked for, what would have been accepted, and where the list is to be
 * seen.  An error that says nothing of the kind leaves the reader
 * guessing.
 */
ATF_TC_WITHOUT_HEAD(an_unknown_value_says_what_is_accepted);
ATF_TC_BODY(an_unknown_value_says_what_is_accepted, tc)
{
	char buf[160];

	platform_value_invalid("hw.platform.other",
	    "hw.platform.other_values", test_platform_values, "enabled", buf,
	    sizeof(buf));
	ATF_CHECK_STREQ(buf, "hw.platform.other: invalid value \"enabled\"; "
	    "expected auto, off, on (hw.platform.other_values)");
	/* A value that is not there at all. */
	platform_value_invalid("hw.platform.fixture",
	    "hw.platform.fixture_values", test_platform_values, "1", buf,
	    sizeof(buf));
	ATF_CHECK_STREQ(buf, "hw.platform.fixture: invalid value \"1\"; "
	    "expected auto, off, on (hw.platform.fixture_values)");
}

/*
 * The message for a value that is too long to be a word: it says that the
 * value is too long, shows as much of it as fits, and names the words
 * that are accepted.  A message that says "invalid value """ says nothing
 * about which value was refused.
 */
ATF_TC_WITHOUT_HEAD(a_too_long_value_says_what_was_refused);
ATF_TC_BODY(a_too_long_value_says_what_was_refused, tc)
{
	char buf[160];

	platform_value_too_long("hw.platform.fixture",
	    "hw.platform.fixture_values", test_platform_values,
	    "this-is-far-too-long", buf, sizeof(buf));
	ATF_CHECK_STREQ(buf, "hw.platform.fixture: value too long "
	    "(\"this-is-far-too-long\"); expected auto, off, on "
	    "(hw.platform.fixture_values)");
}

/*
 * The word as it is shown: the control characters are escaped, so that a
 * value with a newline in it cannot make the message look like two
 * messages.
 */
ATF_TC_WITHOUT_HEAD(a_control_character_is_escaped);
ATF_TC_BODY(a_control_character_is_escaped, tc)
{
	char buf[160];
	char shown[64];

	platform_value_escape("bad\nvalue", shown, sizeof(shown));
	ATF_CHECK_STREQ(shown, "bad\\x0avalue");
	platform_value_escape("tab\there", shown, sizeof(shown));
	ATF_CHECK_STREQ(shown, "tab\\x09here");
	/* A word of ordinary characters is left as it is. */
	platform_value_escape("enabled", shown, sizeof(shown));
	ATF_CHECK_STREQ(shown, "enabled");
	/* The message of an invalid value carries the escaped word. */
	platform_value_invalid("hw.platform.other",
	    "hw.platform.other_values", test_platform_values,
	    "bad\nplatform: accepted value", buf, sizeof(buf));
	ATF_CHECK_STREQ(buf, "hw.platform.other: invalid value "
	    "\"bad\\x0aplatform: accepted value\"; expected auto, off, on "
	    "(hw.platform.other_values)");
}

/*
 * The "active" sysctls say on or off, from the table of the knob, and
 * never a number.
 */
ATF_TC_WITHOUT_HEAD(the_active_word);
ATF_TC_BODY(the_active_word, tc)
{
	static const struct platform_value mappings[] = {
		FIXTURE_KNOB_VALUES
	};
	static const struct platform_value fixup[] = {
		FIXTURE_KNOB_VALUES
	};
	static const struct platform_value none[] = { { NULL, PQ_VALUE_OFF } };

	ATF_CHECK_STREQ(platform_active_word(mappings, 1), "on");
	ATF_CHECK_STREQ(platform_active_word(mappings, 0), "off");
	ATF_CHECK_STREQ(platform_active_word(fixup, 1), "on");
	ATF_CHECK_STREQ(platform_active_word(fixup, 0), "off");
	/* Any non-zero state is on. */
	ATF_CHECK_STREQ(platform_active_word(mappings, 7), "on");
	ATF_CHECK_STREQ(platform_active_word(mappings, -1), "on");
	/* A table with no words still answers with a word. */
	ATF_CHECK_STREQ(platform_active_word(none, 1), "on");
	ATF_CHECK_STREQ(platform_active_word(none, 0), "off");
}

/*
 * A write is one word and nothing else: a NUL inside it would hide what
 * follows, so it is refused; one NUL at the end, as a client that sends its
 * terminator writes, is tolerated.
 */
ATF_TC_WITHOUT_HEAD(a_word_is_clean);
ATF_TC_BODY(a_word_is_clean, tc)
{

	ATF_CHECK(platform_word_is_clean("on", 2));
	ATF_CHECK(platform_word_is_clean("on\0", 3));
	ATF_CHECK(!platform_word_is_clean("on\0x", 4));
	ATF_CHECK(!platform_word_is_clean("on\0\0", 4));
	ATF_CHECK(!platform_word_is_clean("\0on", 3));
	ATF_CHECK(platform_word_is_clean("", 0));
	ATF_CHECK(platform_word_is_clean("\0", 1));
	ATF_CHECK(!platform_word_is_clean("\0\0", 2));
	ATF_CHECK(!platform_word_is_clean("a\0b\0", 4));
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, word_to_value);
	ATF_TP_ADD_TC(tp, unknown_word_is_not_used);
	ATF_TP_ADD_TC(tp, value_to_word);
	ATF_TP_ADD_TC(tp, values_list);
	ATF_TP_ADD_TC(tp, the_platform_wins);
	ATF_TP_ADD_TC(tp, an_unknown_value_says_what_is_accepted);
	ATF_TP_ADD_TC(tp, a_too_long_value_says_what_was_refused);
	ATF_TP_ADD_TC(tp, a_control_character_is_escaped);
	ATF_TP_ADD_TC(tp, the_active_word);
	ATF_TP_ADD_TC(tp, a_word_is_clean);
	return (atf_no_error());
}
