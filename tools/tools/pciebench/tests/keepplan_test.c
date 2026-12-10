/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The plan of a run of the kernel module for the kept range input. */

#include "check.h"
#include "../shared/keepplan.h"

static void
test_plan(void)
{
	struct pb_keep_plan p;

	/* Not asked: nothing is kept, whatever the kernel has. */
	p = pb_keep_plan(true, PB_KEEP_OFF);
	CHECK(!p.do_keep && p.refusal == NULL);
	p = pb_keep_plan(false, PB_KEEP_OFF);
	CHECK(!p.do_keep && p.refusal == NULL);
	/* Asked, and the kernel has kept ranges: keep. */
	p = pb_keep_plan(true, PB_KEEP_ON);
	CHECK(p.do_keep && p.refusal == NULL);
	/* Asked on a kernel without them: refused with the reason, no keep. */
	p = pb_keep_plan(false, PB_KEEP_ON);
	CHECK(!p.do_keep);
	CHECK(p.refusal != NULL);
	if (p.refusal != NULL)
		CHECK(strstr(p.refusal, "this kernel has no kept ranges") !=
		    NULL);
}

static void
test_words(void)
{
	enum pb_keep k = PB_KEEP_ON;

	CHECK_STR(pb_keep_word(PB_KEEP_OFF), "off");
	CHECK_STR(pb_keep_word(PB_KEEP_ON), "on");
	CHECK_STR(PB_KEEP_VALUES, "off on");
	CHECK(pb_keep_parse("off", &k) && k == PB_KEEP_OFF);
	CHECK(pb_keep_parse("on", &k) && k == PB_KEEP_ON);
	/* One value per knob: no numbers, no case folding, no empty text. */
	CHECK(!pb_keep_parse("1", &k));
	CHECK(!pb_keep_parse("0", &k));
	CHECK(!pb_keep_parse("ON", &k));
	CHECK(!pb_keep_parse("", &k));
	CHECK(!pb_keep_parse("on ", &k));
	CHECK(k == PB_KEEP_ON);
}

#define	STATUS_ROOM	160
#define	SHORT_ROOM	24
#define	ERR_BUSY	16
#define	ERR_NOENT	2
#define	WORD_NOENT	"no such kept range"

/* A release that fails after a measure that failed says both, in that order. */
static void
test_release_status(void)
{
	char status[STATUS_ROOM], small[SHORT_ROOM];

	/* Released: nothing is said. */
	strlcpy(status, "ok", sizeof(status));
	pb_release_status(status, sizeof(status), 0, 0, "");
	CHECK_STR(status, "ok");
	/* The measure was fine and the release failed: the release is the cause. */
	strlcpy(status, "ok", sizeof(status));
	pb_release_status(status, sizeof(status), 0, ERR_NOENT, WORD_NOENT);
	CHECK(strstr(status, "could not be released") != NULL);
	CHECK(strstr(status, WORD_NOENT) != NULL);
	CHECK(strstr(status, "ok") == NULL);
	/* The measure failed first: its reason stays, and the release is added. */
	strlcpy(status, "refused: device is not in power state D0",
	    sizeof(status));
	pb_release_status(status, sizeof(status), ERR_BUSY, ERR_NOENT,
	    WORD_NOENT);
	CHECK(strncmp(status, "refused: device is not in power state D0",
	    strlen("refused: device is not in power state D0")) == 0);
	CHECK(strstr(status, "and the kept range could not be released") != NULL);
	/* A status that has no room is cut, never overrun. */
	strlcpy(small, "refused: busy", sizeof(small));
	pb_release_status(small, sizeof(small), ERR_BUSY, ERR_NOENT, WORD_NOENT);
	CHECK(strlen(small) < sizeof(small));
	CHECK(strncmp(small, "refused: busy", strlen("refused: busy")) == 0);
}

int
main(void)
{

	test_plan();
	test_words();
	test_release_status();
	return (CHECK_DONE());
}
