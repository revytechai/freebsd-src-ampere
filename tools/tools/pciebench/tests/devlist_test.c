/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include "check.h"
#include "../devlist.h"

int
main(void)
{
	struct pcisel s, t;
	char buf[64];

	s = (struct pcisel){ .pc_domain = 0, .pc_bus = 12, .pc_dev = 3,
	    .pc_func = 0 };
	sel_format(&s, buf, sizeof(buf));
	CHECK_STR(buf, "0:12:3:0");
	CHECK(sel_parse("0:12:3:0", &t));
	CHECK(sel_equal(&s, &t));
	CHECK(sel_parse("1:255:31:7", &t));
	CHECK(t.pc_domain == 1 && t.pc_bus == 255 && t.pc_dev == 31 &&
	    t.pc_func == 7);
	CHECK(!sel_equal(&s, &t));

	/* What is not four decimal fields is refused, and so is a field too wide. */
	/* What the tool prints, the prefix and the formatted selector, parses. */
	{
		char printed[SEL_TEXT_MAX + 8];

		snprintf(printed, sizeof(printed), SEL_PREFIX "%s", buf);
		CHECK(sel_parse(printed, &t));
		CHECK(sel_equal(&s, &t));
	}
	/* The form that --list and the measure ids print is accepted. */
	CHECK(sel_parse("pci0:12:3:0", &t));
	CHECK(sel_equal(&s, &t));
	CHECK(!sel_parse("pci", &t));
	CHECK(!sel_parse("pcix0:12:3:0", &t));
	CHECK(!sel_parse("", &t));
	CHECK(!sel_parse("0:12:3", &t));
	CHECK(!sel_parse("0:12:3:0:1", &t));
	CHECK(!sel_parse("0:12:3:x", &t));
	CHECK(!sel_parse("0:256:3:0", &t));
	CHECK(!sel_parse("0:12:32:0", &t));
	CHECK(!sel_parse("0:12:3:8", &t));
	CHECK(!sel_parse("0:12:3:0 ", &t));
	CHECK(!sel_parse(NULL, &t));
	return (CHECK_DONE());
}
