/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The row of the made-up platform of the tests with the device windows. */

#include <sys/param.h>
#include <sys/platform_quirks.h>

#include "fixture_memory.h"
#include "fixture_platform.h"

static const struct platform_window fixture_windows[] = {
	{ 0, FIXTURE_WINDOW_LOW_END },
	{ FIXTURE_WINDOW_HIGH0_START, FIXTURE_WINDOW_HIGH0_END },
	{ FIXTURE_WINDOW_HIGH1_START, FIXTURE_WINDOW_HIGH1_END },
};

const struct platform_quirk_entry fixture_memory = {
	.platform = &fixture_acpi_platform,
	.flags = PQ_PCIE_DEVICE_MAPPINGS | PQ_ALIGN_FIXUP,
	.reference = FIXTURE_REFERENCE,
	.windows = fixture_windows,
	.nwindows = nitems(fixture_windows),
};
PLATFORM_QUIRK_ENTRY(fixture_memory);
