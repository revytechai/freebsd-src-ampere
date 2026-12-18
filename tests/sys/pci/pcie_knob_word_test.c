/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the match of the word of a knob against the words it accepts
 * (pcie_knob_word.h): exact, with no prefix and no trailing text, nothing
 * read past the room of a word.
 */

#include <sys/param.h>

#include <stdint.h>
#include <string.h>

#include <atf-c.h>

#include <dev/pci/pcie_knob_word.h>

/* The room for a word, with its end. */
#define	ROOM	8

static const char *const list[] = { "auto", "off", "on" };

/* Every word of the list is found at its place. */
ATF_TC_WITHOUT_HEAD(every_word_is_found_at_its_place);
ATF_TC_BODY(every_word_is_found_at_its_place, tc)
{
	u_int i;

	for (i = 0; i < nitems(list); i++)
		ATF_CHECK_EQ((u_int)pcie_knob_word_find(list[i], list,
		    nitems(list), ROOM), i);
}

/*
 * Anything that is not exactly a word is not found: a prefix, a longer word,
 * trailing text, other case, a number, the empty word.
 */
ATF_TC_WITHOUT_HEAD(only_an_exact_word_is_found);
ATF_TC_BODY(only_an_exact_word_is_found, tc)
{
	static const char *const bad[] = { "au", "autox", "auto ", " auto",
	    "auto\n", "AUTO", "On", "0", "1", "-1", "" };
	u_int i;

	for (i = 0; i < nitems(bad); i++)
		ATF_CHECK_EQ_MSG(pcie_knob_word_find(bad[i], list,
		    nitems(list), ROOM), PCIE_KNOB_WORD_NOT_FOUND,
		    "\"%s\"", bad[i]);
}

/*
 * A word as long as the room, or longer, is not one, and is not read past the
 * room: the string here has no end for a long way and the search stops.
 */
ATF_TC_WITHOUT_HEAD(a_word_as_long_as_the_room_is_not_a_word);
ATF_TC_BODY(a_word_as_long_as_the_room_is_not_a_word, tc)
{
	char word[ROOM + 2];

	memset(word, 'a', sizeof(word));
	word[sizeof(word) - 1] = '\0';
	ATF_CHECK_EQ(pcie_knob_word_find(word, list, nitems(list), ROOM),
	    PCIE_KNOB_WORD_NOT_FOUND);
	/* "auto" in a room of 4 has no room for its end: not found. */
	ATF_CHECK_EQ(pcie_knob_word_find("auto", list, nitems(list), 4),
	    PCIE_KNOB_WORD_NOT_FOUND);
	ATF_CHECK_EQ(pcie_knob_word_find("auto", list, nitems(list), 5), 0);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, every_word_is_found_at_its_place);
	ATF_TP_ADD_TC(tp, only_an_exact_word_is_found);
	ATF_TP_ADD_TC(tp, a_word_as_long_as_the_room_is_not_a_word);
	return (atf_no_error());
}
