/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The memory quirks of the Ampere Altra: a write with discontiguous byte
 * enables to a Normal mapping of a PCIe window can go to the wrong address,
 * so the device mappings of the platform are forced to Device-nGnRE, and the
 * alignment faults that Device memory takes are emulated.  The row also
 * carries the device windows where the forced mappings apply.
 */

#include <sys/param.h>
#include <sys/platform_quirks.h>

#include <arm64/ampere/altra/altra_platform.h>

/*
 * The device windows of the Ampere Altra: below 2 GiB, and the two high
 * windows at 0x2000_0000_0000 and 0x6000_0000_0000.
 */
#define	ALTRA_WINDOW_LOW_END		0x80000000UL
#define	ALTRA_WINDOW_HIGH0_START	0x200000000000UL
#define	ALTRA_WINDOW_HIGH0_END		0x400000000000UL
#define	ALTRA_WINDOW_HIGH1_START	0x600000000000UL
#define	ALTRA_WINDOW_HIGH1_END		0x800000000000UL

static const struct platform_window altra_windows[] = {
	{ 0, ALTRA_WINDOW_LOW_END },
	{ ALTRA_WINDOW_HIGH0_START, ALTRA_WINDOW_HIGH0_END },
	{ ALTRA_WINDOW_HIGH1_START, ALTRA_WINDOW_HIGH1_END },
};

static const struct platform_quirk_entry altra_memory = {
	.platform = &altra_platform,
	.flags = PQ_PCIE_DEVICE_MAPPINGS | PQ_ALIGN_FIXUP,
	.reference = ALTRA_REFERENCE,
	.windows = altra_windows,
	.nwindows = nitems(altra_windows),
};
PLATFORM_QUIRK_ENTRY(altra_memory);
