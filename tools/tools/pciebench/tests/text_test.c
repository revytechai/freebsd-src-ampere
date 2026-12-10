/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The text report: no line is wider than a terminal, a measure shows its title,
 * a measure that has no value says why, and a size is written in a unit that
 * keeps it whole (a small BAR is never "0 MiB").
 */

#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "../pciebench.h"

#define	REPORT_WIDTH_LIMIT	78

static size_t
longest_line(const char *text)
{
	size_t best = 0;

	while (*text != '\0') {
		size_t n = strcspn(text, "\n");

		if (n > best)
			best = n;
		text += n;
		if (*text == '\n')
			text++;
	}
	return (best);
}

int
main(void)
{
	struct bench b;
	struct options o = { .runs = 2, .min_bar = 1024ULL * 1024 };
	struct hostinfo h = { .hostname = "host", .machine = "arm64",
	    .kern_ident = "GENERIC", .ncpu = 128,
	    .started = "2026-12-09T09:00:00Z" };
	char size[SIZE_TEXT_MAX], *text;
	size_t len;
	FILE *f;

	bench_init(&b, 2);
	for (int r = 0; r < 2; r++)
		bench_add(&b, "bar.pci0:12:3:0.reg16.wc.random_latency",
		    "BAR random read latency", "ns", ROLE_PROBE,
		    DIR_LOWER_IS_BETTER, 700.0 + r);
	bench_unavailable(&b, "bar.pci0:13:1:0.reg20.uc.stream_bw",
	    "BAR streaming read bandwidth", UNAVAILABLE_NOT_READABLE,
	    "the device is not in power state D0 and a read of it may not be "
	    "answered, so the tool leaves it alone and says so, wide");
	b.dropped = 3;
	{
		struct mapping m = { .reg = 20, .asked_value = 3,
		    .granted_value = 6, .access = MAP_ACCESS_READ_WRITE };

		strlcpy(m.asked, "write-combining", sizeof(m.asked));
		strlcpy(m.granted, "device-nGnRE-bulk", sizeof(m.granted));
		bench_add_mapping(&b, &m);
	}
	f = open_memstream(&text, &len);
	report_text(f, &b, &o, &h);
	fclose(f);
	CHECK(strstr(text, "BAR random read latency") != NULL);
	CHECK(strstr(text, "lower is better") != NULL);
	CHECK(strstr(text, "must not move") != NULL);
	CHECK(strstr(text, "3 values could not be kept") != NULL);
	CHECK(strstr(text, "fewer runs") != NULL);
	CHECK(strstr(text, "128 CPUs") != NULL);
	CHECK(strstr(text, "not available (not readable)") != NULL);
	CHECK(strstr(text, "wide") != NULL);
	CHECK(strstr(text, "asked write-combining, access read-write,\n"
	    "      got device-nGnRE-bulk") != NULL);
	CHECK(longest_line(text) <= REPORT_WIDTH_LIMIT);
	free(text);
	bench_free(&b);

	/* One CPU is not "1 CPUs". */
	h.ncpu = 1;
	bench_init(&b, 1);
	f = open_memstream(&text, &len);
	report_text(f, &b, &o, &h);
	fclose(f);
	CHECK(strstr(text, "1 CPU\n") != NULL);
	free(text);
	bench_free(&b);

	/* The list: one BAR a line, none over the width, and a device that is
	 * not a display device says so with a dash. */
	{
		struct devlist dl;
		struct devinfo devs[2];

		memset(devs, 0, sizeof(devs));
		devs[0].display = true;
		devs[0].class = 3;
		devs[0].nbar = BARS_MAX;
		for (int i = 0; i < BARS_MAX; i++)
			devs[0].bar[i] = (struct bar){ .reg = 16 + 4 * i,
			    .prefetchable = true, .enabled = i != 2,
			    .length = 262144ULL << i };
		devs[1].class = 6;
		dl.dev = devs;
		dl.n = 2;
		f = open_memstream(&text, &len);
		list_text(f, &dl, &o);
		fclose(f);
		CHECK(longest_line(text) <= REPORT_WIDTH_LIMIT);
		CHECK(strstr(text, "256 KiB") != NULL);
		CHECK(strstr(text, "skipped: under --min-bar-size 1 MiB") != NULL);
		CHECK(strstr(text, "reg16:") != NULL);
		CHECK(strstr(text, "subclass") != NULL);
		CHECK(strstr(text, "decoding off") != NULL);
		CHECK(strstr(text, "   -\n") != NULL);
		free(text);
	}

	size_format(262144, size, sizeof(size));
	CHECK_STR(size, "256 KiB");
	size_format(16ULL * 1024 * 1024, size, sizeof(size));
	CHECK_STR(size, "16 MiB");
	size_format(32ULL * 1024 * 1024 * 1024, size, sizeof(size));
	CHECK_STR(size, "32 GiB");
	size_format(1536 * 1024, size, sizeof(size));
	CHECK_STR(size, "1536 KiB");
	size_format(64 * 1024, size, sizeof(size));
	CHECK_STR(size, "64 KiB");
	size_format(0, size, sizeof(size));
	CHECK_STR(size, "0 bytes");
	return (CHECK_DONE());
}
