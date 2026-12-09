/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/pciio.h>

#include <stdio.h>

#include "pciebench.h"

static const int widths[] = { 1, 2, 4 };

/* One pass over every register of every device at one width. */
static void
cfg_pass(int fd, const struct bench *b, const struct options *o, int width,
    uint64_t *ok)
{
	struct pci_io io;

	for (size_t d = 0; d < b->devs.n; d++) {
		const struct devinfo *di = &b->devs.dev[d];

		if (o->have_dev && !sel_equal(&di->sel, &o->dev))
			continue;
		for (int reg = 0; reg + width <= CFG_SPACE_BYTES; reg += width) {
			io.pi_sel = di->sel;
			io.pi_reg = reg;
			io.pi_width = width;
			io.pi_data = 0;
			if (ioctl(fd, PCIOCREAD, &io) == 0)
				(*ok)++;
		}
	}
}

void
cfg_run(struct bench *b, int fd, const struct options *o)
{
	char id[MEASURE_ID_MAX], title[MEASURE_TITLE_MAX];

	for (size_t w = 0; w < (sizeof(widths) / sizeof(widths[0])); w++) {
		uint64_t ok = 0, t0, t1;

		snprintf(id, sizeof(id), "cfg.read.w%d", widths[w]);
		snprintf(title, sizeof(title),
		    "Configuration space reads of %d byte%s, every device",
		    widths[w], widths[w] == 1 ? "" : "s");
		if (!o->do_cfg) {
			bench_unavailable(b, id, title, UNAVAILABLE_SKIPPED,
			    "switched off by an option");
			continue;
		}
		t0 = now_ns();
		for (int p = 0; p < o->cfg_passes; p++)
			cfg_pass(fd, b, o, widths[w], &ok);
		t1 = now_ns();
		if (ok == 0 || t1 == t0) {
			bench_unavailable(b, id, title, UNAVAILABLE_ERROR,
			    "no read of the configuration space succeeded");
			continue;
		}
		bench_add(b, id, title, "reads/s", ROLE_PROBE,
		    DIR_HIGHER_IS_BETTER,
		    (double)ok / ((double)(t1 - t0) / NS_PER_SEC));
	}
}
