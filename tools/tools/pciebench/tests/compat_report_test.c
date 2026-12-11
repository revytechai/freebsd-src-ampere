/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The document of the compatibility suite, from made-up rows, for the schema
 * check (schema_test.sh validates what this prints), and the text table.
 * usage: compat_report_test json | text
 */

#include <errno.h>
#include <string.h>

#include "../compat.h"

static struct compat_result result;

static void
fill(void)
{
	struct compat_bar *b = &result.bar[0];

	result.nbars = 2;
	result.counter = true;
	b->sel = (struct pcisel){ .pc_bus = 13 };
	b->reg = 16;
	b->length = 1ULL << 28;
	b->run = true;
	compat_add(b, "map.ro.plain", COMPAT_OK, 0, COMPAT_CLASS_SAME,
	    COMPAT_MEMTYPE_NONE, NULL);
	compat_add(b, "map.rw.fixed_excl", COMPAT_ERRNO, ENOMEM,
	    COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
	compat_add(b, "granted.rw.wc", COMPAT_OK, 0, COMPAT_CLASS_GRANTED_WORD,
	    COMPAT_MEMTYPE_NONE, NULL);
	compat_word_last(b, "device-nGnRE-bulk");
	compat_add(b, "load.unaligned8.rw", COMPAT_SIGBUS, 0,
	    COMPAT_CLASS_UNTIL_EL0_FIXUP, COMPAT_MEMTYPE_DEVICE, NULL);
	compat_add(b, "store.aligned.rw", COMPAT_NOT_RUN, 0, COMPAT_CLASS_SAME,
	    COMPAT_MEMTYPE_NONE, "stores are made only where allowed");
	b = &result.bar[1];
	b->sel = (struct pcisel){ .pc_bus = 14 };
	b->reg = 20;
	strlcpy(b->why, "memory decoding is off", sizeof(b->why));
}

int
main(int argc, char **argv)
{
	struct hostinfo h = { .hostname = "host", .machine = "arm64",
	    .osrelease = "16.0-CURRENT", .kern_ident = "GENERIC", .ncpu = 128,
	    .started = "2026-12-10T09:00:00Z" };

	fill();
	if (argc == 2 && strcmp(argv[1], "json") == 0)
		compat_report_json(stdout, &result, &h);
	else
		compat_report_text(stdout, &result);
	return (0);
}
