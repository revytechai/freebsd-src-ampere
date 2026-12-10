/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Prints a document of the tool from made-up data, for schema_test.sh to check
 * against the schema: "result" for --json, "list" for --list --json.
 */

#include <stdlib.h>
#include <string.h>

#include "../pciebench.h"

static void
fill(struct bench *b)
{
	struct devinfo d;
	struct mapping m;
	struct sysctl_obs *s;

	memset(&d, 0, sizeof(d));
	d.sel = (struct pcisel){ .pc_domain = 0, .pc_bus = 12, .pc_dev = 3,
	    .pc_func = 0 };
	d.vendor = 0x1002;
	d.device = 0x7480;
	d.class = 3;
	d.display = true;
	d.nbar = 1;
	d.bar[0] = (struct bar){ .reg = 0x10, .prefetchable = true,
	    .is64 = true, .enabled = true, .length = 1ULL << 28 };
	b->devs.dev = malloc(sizeof(d));
	b->devs.dev[0] = d;
	b->devs.n = 1;

	for (int r = 0; r < b->runs; r++) {
		b->run = r;
		bench_add(b, "cfg.read.w4", "Configuration reads", "reads/s",
		    ROLE_PROBE, DIR_HIGHER_IS_BETTER, 1000.0 + r);
		bench_add(b, "ram.copy", "RAM copy", "MiB/s", ROLE_CONTROL,
		    DIR_HIGHER_IS_BETTER, 9000.0 - r);
		s = bench_sysctl(b, "machdep.pcie_device_mappings.align_fixups",
		    SYSCTL_KIND_U64);
		s->available = true;
		s->num[s->nvalues++] = (uint64_t)r;
		s = bench_sysctl(b, "machdep.pcie_device_mappings.active",
		    SYSCTL_KIND_BOOL);
		s->available = true;
		s->num[s->nvalues++] = 1;
		s = bench_sysctl(b, "machdep.pcie_device_mappings.enable",
		    SYSCTL_KIND_STRING);
		s->available = true;
		strlcpy(s->text[s->nvalues++], "auto", SYSCTL_TEXT_MAX);
	}
	bench_add(b, "bar.pci0:12:3:0.reg16.wc.random_latency", "latency",
	    "ns", ROLE_PROBE, DIR_LOWER_IS_BETTER, 700.0);
	/* One measure that has no value for each reason there is. */
	for (int code = UNAVAILABLE_NONE; code < UNAVAILABLE_COUNT; code++) {
		char id[MEASURE_ID_MAX];

		snprintf(id, sizeof(id), "unavailable.%d", code);
		bench_unavailable(b, id, "no value", (enum unavailable_code)code,
		    unavailable_word((enum unavailable_code)code));
	}
	/* One that failed in a later run, after it had given values. */
	bench_unavailable(b, "cfg.read.w4", "Configuration reads",
	    UNAVAILABLE_ERROR, "a run failed");
	b->dropped = 2;
	memset(&m, 0, sizeof(m));
	m.sel = d.sel;
	m.reg = 0x10;
	strlcpy(m.asked, "write-combining", sizeof(m.asked));
	m.asked_value = 3;
	m.granted_value = 6;
	m.access = MAP_ACCESS_READ_WRITE;
	strlcpy(m.granted, "device-nGnRE-bulk", sizeof(m.granted));
	bench_add_mapping(b, &m);
	m.access = MAP_ACCESS_READ_ONLY;
	m.granted_value = 1;
	strlcpy(m.granted, "uncacheable", sizeof(m.granted));
	bench_add_mapping(b, &m);
}

int
main(int argc, char **argv)
{
	struct bench b;
	struct options o = { .runs = 3, .bar_span = 1 << 24, .rand_loads = 100,
	    .cfg_passes = 2, .ram_bytes = 1 << 20, .ram_copies = 1,
	    .exec_count = 1, .min_bar = 1ULL << 30 };
	struct hostinfo h = { .hostname = "host\"q", .machine = "arm64",
	    .osrelease = "16.0-CURRENT", .kern_ident = "GENERIC",
	    .kern_version = "FreeBSD 16.0-CURRENT", .ncpu = 128,
	    .started = "2026-12-09T09:00:00Z" };

	if (argc != 2)
		return (2);
	bench_init(&b, o.runs);
	fill(&b);
	if (strcmp(argv[1], "list") == 0)
		list_json(stdout, &b.devs, &o, &h);
	else
		report_json(stdout, &b, &o, &h);
	bench_free(&b);
	return (0);
}
