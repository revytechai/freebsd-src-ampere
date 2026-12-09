/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The configuration reads are timed for each device and in total. */

#include <string.h>

#include "check.h"
#include "../pciebench.h"

/* A device that answers nothing: reads of it fail. */
#define	DEAD_SLOT	9

bool
pci_cfg_read(int fd __unused, const struct pcisel *sel, int reg __unused,
    int width __unused, uint32_t *out)
{

	if (sel->pc_dev == DEAD_SLOT)
		return (false);
	*out = 0;
	return (true);
}

static const struct measure *
find(const struct bench *b, const char *id)
{

	for (size_t i = 0; i < b->nm; i++)
		if (strcmp(b->m[i].id, id) == 0)
			return (&b->m[i]);
	return (NULL);
}

int
main(void)
{
	struct bench b;
	struct options o = { .do_cfg = true, .cfg_passes = 2 };
	struct devinfo devs[3] = {
		{ .sel = { .pc_domain = 12, .pc_bus = 3, .pc_dev = 0 } },
		{ .sel = { .pc_domain = 2, .pc_bus = 2, .pc_dev = 0,
		    .pc_func = 1 } },
		{ .sel = { .pc_domain = 4, .pc_bus = 1, .pc_dev = DEAD_SLOT } },
	};
	const struct measure *m;

	bench_init(&b, 1);
	b.devs.dev = devs;
	b.devs.n = 3;
	cfg_run(&b, -1, &o);
	CHECK((m = find(&b, "cfg.read.w4")) != NULL && m->nvalues == 1);
	CHECK((m = find(&b, "cfg.pci12:3:0:0.read.w1")) != NULL &&
	    m->nvalues == 1);
	CHECK((m = find(&b, "cfg.pci12:3:0:0.read.w4")) != NULL &&
	    m->nvalues == 1);
	CHECK((m = find(&b, "cfg.pci2:2:0:1.read.w2")) != NULL &&
	    m->nvalues == 1);
	/* A device that answers nothing says so, and the total goes on. */
	CHECK((m = find(&b, "cfg.pci4:1:9:0.read.w4")) != NULL &&
	    m->nvalues == 0 && m->unavailable == UNAVAILABLE_ERROR);
	CHECK(strstr(find(&b, "cfg.pci4:1:9:0.read.w4")->reason, "root") != NULL);
	/* Three widths, a total and a measure per device each. */
	CHECK(b.nm == 3 * (1 + 3));
	/* With --device only that device is timed. */
	b.devs.dev = NULL;
	bench_free(&b);
	bench_init(&b, 1);
	b.devs.dev = devs;
	b.devs.n = 3;
	o.have_dev = true;
	o.dev = devs[1].sel;
	cfg_run(&b, -1, &o);
	CHECK(find(&b, "cfg.pci12:3:0:0.read.w4") == NULL);
	CHECK(find(&b, "cfg.pci2:2:0:1.read.w4") != NULL);
	b.devs.dev = NULL;
	bench_free(&b);
	/* Switched off: the three totals are skipped, no device is timed. */
	bench_init(&b, 1);
	b.devs.dev = devs;
	b.devs.n = 3;
	o = (struct options){ .do_cfg = false, .cfg_passes = 2 };
	cfg_run(&b, -1, &o);
	CHECK(b.nm == 3);
	CHECK((m = find(&b, "cfg.read.w2")) != NULL &&
	    m->unavailable == UNAVAILABLE_SKIPPED);
	b.devs.dev = NULL;
	bench_free(&b);
	return (CHECK_DONE());
}
