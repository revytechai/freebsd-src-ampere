/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The only file of the module that stores into a device window, and only when
 * debug.pciebench.allow_write is "on".  What it writes, and where: aligned
 * eight- and sixteen-byte stores of a pattern into the last window of the BAR
 * that was named (the farthest from the start of its memory, where firmware
 * keeps its frame buffer), through a Device mapping, and after each pass a readback that counts the words that do
 * not hold the pattern.  One page is written and read back first; a window that
 * does not hold it is not a writable memory window and nothing more is
 * written.  A device that a driver other than the display stub owns is not
 * written to.  No memcpy, memset or bcopy touches the window.  See
 * pciebench(8).
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>

#include <vm/vm.h>
#include <vm/pmap.h>

#include "pciebench_kmod.h"
#include "units.h"
#include "writepat.h"

/* The bytes written and read back before anything is timed: one page. */
#define	PB_WRITE_PROBE_BYTES	PAGE_SIZE

/* The words of the status of the write test. */
#define	PB_WRITE_STATUS_NOT_RUN		"not run"
#define	PB_WRITE_STATUS_OK		"ok"
#define	PB_WRITE_STATUS_KEPT		"not run: Normal-attribute stores are the "\
					"erratum case, and keep is on"
#define	PB_WRITE_STATUS_NOT_WRITABLE	"not writable: the window does not hold what was written"
#define	PB_WRITE_STATUS_MAP		"error: the window could not be mapped; "\
					"is the BAR larger than one window?"

static uint64_t
pb_write_now_ns(void)
{
	struct timespec ts;

	nanouptime(&ts);
	return ((uint64_t)ts.tv_sec * UNIT_NS_PER_SEC + (uint64_t)ts.tv_nsec);
}

static uint64_t
pb_write_kibps(uint64_t bytes, uint64_t ns)
{

	if (ns == 0)
		return (0);
	return (bytes / UNIT_BYTES_PER_KIB * UNIT_NS_PER_SEC / ns);
}

/*
 * The stores of one mapping: the probe page, then both widths timed, each read
 * back.  false when the probe page does not read back.
 */
static bool
pb_write_mapping(volatile uint64_t *p, uint64_t span, uint64_t *kibps8,
    uint64_t *kibps16)
{
	uint64_t t0, t1, words = span / WRITE_BYTES_8;

	write_stores_8(p, PB_WRITE_PROBE_BYTES / WRITE_BYTES_8,
	    WRITE_PATTERN_SEED_8);
	if (write_mismatches(p, PB_WRITE_PROBE_BYTES / WRITE_BYTES_8,
	    WRITE_PATTERN_SEED_8) != 0)
		return (false);
	t0 = pb_write_now_ns();
	write_stores_8(p, words, WRITE_PATTERN_SEED_8);
	t1 = pb_write_now_ns();
	*kibps8 = pb_write_kibps(span, t1 - t0);
	pb.write_mismatches += write_mismatches(p, words,
	    WRITE_PATTERN_SEED_8);
	t0 = pb_write_now_ns();
	write_stores_16((volatile __uint128_t *)(uintptr_t)p,
	    words / WRITE_WORDS_PER_16, WRITE_PATTERN_SEED_16);
	t1 = pb_write_now_ns();
	*kibps16 = pb_write_kibps(span, t1 - t0);
	pb.write_mismatches += write_mismatches(p, words,
	    WRITE_PATTERN_SEED_16);
	return (true);
}

void
pb_write_clear(void)
{

	strlcpy(pb.write_status, PB_WRITE_STATUS_NOT_RUN,
	    sizeof(pb.write_status));
	pb.write_mismatches = 0;
	pb.dev_write8_kibps = pb.dev_write16_kibps = 0;
}

/*
 * The write test, if it was asked for: the last window of the BAR, through a
 * Device mapping that the module asks for itself, on any kernel.  A store
 * through a Normal mapping of a window is the case of the erratum and is never
 * made: not through write-combining, not uncacheable, and no store at all while
 * the range of the BAR is kept (the mappings are then Normal).  The topology
 * lock is held, so the device cannot go away under the stores.
 */
void
pb_write_run(device_t dev, vm_paddr_t pa, vm_size_t barlen, vm_size_t size)
{
	const char *driver;
	void *base;
	bool holds;

	pb_write_clear();
	if (pb.allow_write != PB_WRITE_ON)
		return;
	if (pb.keep == PB_KEEP_ON) {
		strlcpy(pb.write_status, PB_WRITE_STATUS_KEPT,
		    sizeof(pb.write_status));
		return;
	}
	driver = device_get_driver(dev) != NULL ?
	    device_get_driver(dev)->name : "";
	if (!write_driver_ok(driver)) {
		snprintf(pb.write_status, sizeof(pb.write_status), "refused: "
		    "the driver %s owns the device; nothing was written", driver);
		return;
	}
	base = pmap_mapdev_attr(pa + write_window_offset(barlen, size), size,
	    PB_MEMATTR_DEVICE);
	if (base == NULL) {
		strlcpy(pb.write_status, PB_WRITE_STATUS_MAP,
		    sizeof(pb.write_status));
		return;
	}
	holds = pb_write_mapping(base, size, &pb.dev_write8_kibps,
	    &pb.dev_write16_kibps);
	/* The copies follow the stores, through the same Device mapping. */
	if (holds && pb.write_mismatches == 0)
		pb_copyw_run(base, size);
	pmap_unmapdev(base, size);
	if (!holds)
		strlcpy(pb.write_status, PB_WRITE_STATUS_NOT_WRITABLE,
		    sizeof(pb.write_status));
	else if (pb.write_mismatches != 0)
		snprintf(pb.write_status, sizeof(pb.write_status), "mismatches: "
		    "%ju words did not read back", (uintmax_t)pb.write_mismatches);
	else
		strlcpy(pb.write_status, PB_WRITE_STATUS_OK,
		    sizeof(pb.write_status));
}
