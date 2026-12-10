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

int
main(void)
{

	test_plan();
	test_words();
	return (CHECK_DONE());
}
