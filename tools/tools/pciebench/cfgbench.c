/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <sys/types.h>

#include <stdio.h>

#include "pciebench.h"

static const int widths[] = { 1, 2, 4 };

/* The devices a run reads: every one, or the one --device names. */
static bool
cfg_wanted(const struct options *o, const struct devinfo *di)
{

	return (!o->have_dev || sel_equal(&di->sel, &o->dev));
}

/* Passes over every register of one device at one width; the reads that worked. */
static uint64_t
cfg_device(int fd, const struct devinfo *di, int passes, int width)
{
	uint64_t ok = 0;

	for (int p = 0; p < passes; p++) {
		for (int reg = 0; reg + width <= CFG_SPACE_BYTES; reg += width) {
			uint32_t v;

			if (pci_cfg_read(fd, &di->sel, reg, width, &v))
				ok++;
		}
	}
	return (ok);
}

/* One width over every wanted device: a measure for each, then the total. */
static void
cfg_width(struct bench *b, int fd, const struct options *o, int width)
{
	char id[MEASURE_ID_MAX], title[MEASURE_TITLE_MAX], selstr[SEL_TEXT_MAX];
	uint64_t total_ok = 0, total_ns = 0;

	for (size_t d = 0; d < b->devs.n; d++) {
		const struct devinfo *di = &b->devs.dev[d];
		uint64_t ok, t0, t1;

		if (!cfg_wanted(o, di))
			continue;
		sel_format(&di->sel, selstr, sizeof(selstr));
		snprintf(id, sizeof(id), "cfg." SEL_PREFIX "%s.read.w%d",
		    selstr, width);
		snprintf(title, sizeof(title),
		    "Configuration space reads of %d byte%s, device %s", width,
		    width == 1 ? "" : "s", selstr);
		t0 = now_ns();
		ok = cfg_device(fd, di, o->cfg_passes, width);
		t1 = now_ns();
		if (ok == 0) {
			bench_unavailable(b, id, title, UNAVAILABLE_ERROR,
			    "no read of the configuration space of this device "
			    "succeeded; run as root, or the device does not "
			    "answer configuration reads");
			continue;
		}
		bench_add_rate(b, id, title, "reads/s", ROLE_PROBE, (double)ok,
		    t0, t1);
		total_ok += ok;
		total_ns += t1 - t0;
	}
	snprintf(id, sizeof(id), "cfg.read.w%d", width);
	snprintf(title, sizeof(title),
	    "Configuration space reads of %d byte%s, every device", width,
	    width == 1 ? "" : "s");
	if (total_ok == 0) {
		bench_unavailable(b, id, title, UNAVAILABLE_ERROR,
		    "no read of the configuration space succeeded; run as root, "
		    "or check --device");
		return;
	}
	bench_add_rate(b, id, title, "reads/s", ROLE_PROBE, (double)total_ok,
	    0, total_ns);
}

void
cfg_run(struct bench *b, int fd, const struct options *o)
{
	char id[MEASURE_ID_MAX], title[MEASURE_TITLE_MAX];

	for (size_t w = 0; w < (sizeof(widths) / sizeof(widths[0])); w++) {
		if (o->do_cfg) {
			cfg_width(b, fd, o, widths[w]);
			continue;
		}
		snprintf(id, sizeof(id), "cfg.read.w%d", widths[w]);
		snprintf(title, sizeof(title),
		    "Configuration space reads of %d byte%s, every device",
		    widths[w], widths[w] == 1 ? "" : "s");
		bench_unavailable(b, id, title, UNAVAILABLE_SKIPPED,
		    "switched off by an option");
	}
}
