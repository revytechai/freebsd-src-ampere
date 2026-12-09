/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Is a read of a BAR safe: every doubt is a no.  The configuration space of a
 * made-up device is an array, and the tool's own reader is replaced by one that
 * reads it, or fails, or answers all ones.
 */

#include <string.h>

#include "check.h"
#include "../pciebench.h"

#define	CFG_BYTES	256
#define	PM_CAP_AT	0x40
#define	OTHER_CAP_AT	0x50

static uint8_t cfg[CFG_BYTES];
static int fail_reg;		/* a read of this register fails; -1 for none */

bool
pci_cfg_read(int fd __unused, const struct pcisel *sel __unused, int reg,
    int width, uint32_t *out)
{
	uint32_t v = 0;

	if (reg == fail_reg)
		return (false);
	for (int i = 0; i < width; i++)
		v |= (uint32_t)cfg[reg + i] << (8 * i);
	*out = v;
	return (true);
}

static void
put16(int reg, uint16_t v)
{

	cfg[reg] = v & 0xff;
	cfg[reg + 1] = v >> 8;
}

/* A device that answers, decodes memory, and has no capability. */
static void
device_plain(void)
{

	memset(cfg, 0, sizeof(cfg));
	fail_reg = -1;
	put16(0x00, 0x1002);	/* vendor */
	put16(0x04, 0x0002);	/* command: memory decoding on */
	put16(0x06, 0x0000);	/* status: no capability list */
}

/* The same with a list: other capability, then Power Management. */
static void
device_with_pm(uint16_t pmcs)
{

	device_plain();
	put16(0x06, 0x0010);
	cfg[0x34] = OTHER_CAP_AT;
	cfg[OTHER_CAP_AT] = 0x05;		/* some other capability */
	cfg[OTHER_CAP_AT + 1] = PM_CAP_AT;
	cfg[PM_CAP_AT] = 0x01;			/* Power Management */
	cfg[PM_CAP_AT + 1] = 0;
	put16(PM_CAP_AT + 4, pmcs);
}

int
main(void)
{
	struct pcisel sel = { 0 };
	char why[REASON_MAX];

	device_plain();
	CHECK(bar_readable(0, &sel, why, sizeof(why)));

	device_with_pm(0x0000);
	CHECK(bar_readable(0, &sel, why, sizeof(why)));

	/* Power state D3: no. */
	device_with_pm(0x0003);
	CHECK(!bar_readable(0, &sel, why, sizeof(why)));
	CHECK(strstr(why, "D0") != NULL);

	/* A device that is gone reads all ones: no. */
	memset(cfg, 0xff, sizeof(cfg));
	fail_reg = -1;
	CHECK(!bar_readable(0, &sel, why, sizeof(why)));
	CHECK(strstr(why, "does not answer") != NULL);

	/* A real vendor but a command register of all ones: no. */
	device_plain();
	put16(0x04, 0xffff);
	CHECK(!bar_readable(0, &sel, why, sizeof(why)));

	/* Memory decoding off: no. */
	device_plain();
	put16(0x04, 0x0000);
	CHECK(!bar_readable(0, &sel, why, sizeof(why)));
	CHECK(strstr(why, "decoding") != NULL);

	/* A read that fails at each step of the walk: no, never "probably D0". */
	device_with_pm(0x0000);
	fail_reg = 0x06;
	CHECK(!bar_readable(0, &sel, why, sizeof(why)));
	device_with_pm(0x0000);
	fail_reg = 0x34;
	CHECK(!bar_readable(0, &sel, why, sizeof(why)));
	device_with_pm(0x0000);
	fail_reg = OTHER_CAP_AT;
	CHECK(!bar_readable(0, &sel, why, sizeof(why)));
	device_with_pm(0x0000);
	fail_reg = PM_CAP_AT + 4;
	CHECK(!bar_readable(0, &sel, why, sizeof(why)));
	CHECK(strstr(why, "not known") != NULL);

	/* A list that never ends: no. */
	device_with_pm(0x0000);
	cfg[OTHER_CAP_AT + 1] = OTHER_CAP_AT;
	CHECK(!bar_readable(0, &sel, why, sizeof(why)));
	CHECK(strstr(why, "does not end") != NULL);

	/* A list with no Power Management capability is a device that is on. */
	device_with_pm(0x0003);
	cfg[PM_CAP_AT] = 0x09;
	CHECK(bar_readable(0, &sel, why, sizeof(why)));

	/* --device on a device that is not a display device says so. */
	{
		struct bench b;
		struct options o = { .do_bar = true, .have_dev = true };
		struct devinfo d;

		memset(&d, 0, sizeof(d));
		d.class = 2;			/* a network controller */
		b.devs.dev = &d;
		b.devs.n = 1;
		bench_init(&b, 1);
		b.devs.dev = &d;
		b.devs.n = 1;
		o.dev = d.sel;
		bar_run(&b, -1, &o);
		CHECK(b.nm == 1);
		CHECK(b.m[0].unavailable == UNAVAILABLE_NO_DEVICE);
		CHECK(strstr(b.m[0].reason, "not a display device") != NULL);
		b.devs.dev = NULL;
		b.devs.n = 0;
		bench_free(&b);
	}
	return (CHECK_DONE());
}
