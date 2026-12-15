/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the knob that forces the aligned dword configuration read
 * (pcie_ecam_knob.h): its words, its parse and its resolve, with every value,
 * every refusal class and the boundaries of a word.
 */

#include <sys/param.h>

#include <stdint.h>
#include <string.h>

#include <atf-c.h>

#include <dev/pci/pcie_ecam_knob.h>

/* Every word of the knob parses to its value, and is known. */
ATF_TC_WITHOUT_HEAD(every_word_parses_to_its_value);
ATF_TC_BODY(every_word_parses_to_its_value, tc)
{
	static const struct { const char *word; enum pcie_ecam_knob knob; }
	    words[] = {
		{ PCIE_ECAM_KNOB_WORD_AUTO, PCIE_ECAM_KNOB_AUTO },
		{ PCIE_ECAM_KNOB_WORD_AS_ASKED, PCIE_ECAM_KNOB_AS_ASKED },
		{ PCIE_ECAM_KNOB_WORD_ALIGNED_DWORD,
		    PCIE_ECAM_KNOB_ALIGNED_DWORD },
	};
	bool known;
	size_t i;

	for (i = 0; i < nitems(words); i++) {
		known = false;
		ATF_CHECK_EQ_MSG(pcie_ecam_knob_parse(words[i].word, &known),
		    words[i].knob, "%s", words[i].word);
		ATF_CHECK(known);
		/* And back: the word of a value parses to that value. */
		ATF_CHECK_STREQ(pcie_ecam_knob_word(words[i].knob),
		    words[i].word);
	}
}

/* No word is auto and known; a word that is on no list is auto and unknown. */
ATF_TC_WITHOUT_HEAD(no_word_is_auto_and_a_stray_word_is_unknown);
ATF_TC_BODY(no_word_is_auto_and_a_stray_word_is_unknown, tc)
{
	bool known = false;

	ATF_CHECK_EQ(pcie_ecam_knob_parse(NULL, &known), PCIE_ECAM_KNOB_AUTO);
	ATF_CHECK(known);
	ATF_CHECK_EQ(pcie_ecam_knob_parse("aligned", &known),
	    PCIE_ECAM_KNOB_AUTO);
	ATF_CHECK(!known);
}

/* The list that the sysctl shows is the words, in order, and no others. */
ATF_TC_WITHOUT_HEAD(the_list_is_the_words);
ATF_TC_BODY(the_list_is_the_words, tc)
{

	ATF_CHECK_STREQ(PCIE_ECAM_KNOB_VALUES, "auto as_asked aligned_dword");
}

/*
 * The stricter wins: the aligned dword read is asked for by the platforms or
 * by the knob alone, and a knob that asks nothing cannot take it away.
 */
ATF_TC_WITHOUT_HEAD(the_stricter_of_platforms_and_knob_wins);
ATF_TC_BODY(the_stricter_of_platforms_and_knob_wins, tc)
{
	static const enum pcie_ecam_knob knobs[] = { PCIE_ECAM_KNOB_AUTO,
	    PCIE_ECAM_KNOB_AS_ASKED, PCIE_ECAM_KNOB_ALIGNED_DWORD };
	static const enum pcie_ecam_mode modes[] = { PCIE_ECAM_MODE_AS_ASKED,
	    PCIE_ECAM_MODE_ALIGNED_DWORD };
	enum pcie_ecam_mode got, want;
	size_t i, j;

	for (i = 0; i < nitems(knobs); i++)
		for (j = 0; j < nitems(modes); j++) {
			got = pcie_ecam_knob_resolve(modes[j], knobs[i]);
			want = (knobs[i] == PCIE_ECAM_KNOB_ALIGNED_DWORD ||
			    modes[j] == PCIE_ECAM_MODE_ALIGNED_DWORD) ?
			    PCIE_ECAM_MODE_ALIGNED_DWORD :
			    PCIE_ECAM_MODE_AS_ASKED;
			ATF_CHECK_EQ_MSG(got, want, "knob %s, platforms %s",
			    pcie_ecam_knob_word(knobs[i]),
			    pcie_ecam_mode_word(modes[j]));
		}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, every_word_parses_to_its_value);
	ATF_TP_ADD_TC(tp, no_word_is_auto_and_a_stray_word_is_unknown);
	ATF_TP_ADD_TC(tp, the_list_is_the_words);
	ATF_TP_ADD_TC(tp, the_stricter_of_platforms_and_knob_wins);
	return (atf_no_error());
}
