/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The row of quirks of the made-up platform of the tests. */

#include <sys/param.h>
#include <sys/platform_quirks.h>

#include "fixture_platform.h"

const struct platform_quirk_entry fixture_quirks = {
	.platform = &fixture_acpi_platform,
	.flags = FIXTURE_FLAGS,
	.reference = FIXTURE_REFERENCE,
};
PLATFORM_QUIRK_ENTRY(fixture_quirks);
