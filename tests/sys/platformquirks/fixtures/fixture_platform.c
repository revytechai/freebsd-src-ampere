/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The identities of the made-up platform of the tests. */

#include <sys/param.h>
#include <sys/platform_quirks.h>

#include "fixture_platform.h"

const struct platform_entry fixture_acpi_platform = {
	.match = {
		.kind = PMK_ACPI_OEM,
		.signature = "MCFG",
		.oem_id = FIXTURE_MCFG_OEM_ID,
		.oem_table_id = FIXTURE_MCFG_OEM_TABLE_ID,
		.oem_revision = FIXTURE_MCFG_OEM_REVISION,
	},
	.name = FIXTURE_NAME,
	.reference = FIXTURE_REFERENCE,
};
PLATFORM_ENTRY(fixture_acpi_platform);

const struct platform_entry fixture_fdt_platform = {
	.match = {
		.kind = PMK_FDT_COMPAT,
		.compatible = FIXTURE_FDT_COMPATIBLE,
	},
	.name = FIXTURE_FDT_NAME,
};
PLATFORM_ENTRY(fixture_fdt_platform);
