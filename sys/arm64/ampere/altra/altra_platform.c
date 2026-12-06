/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The identity of the Ampere Altra, for the platform quirk registry.  A
 * firmware that changes the OEM id, the OEM table id or the OEM revision of
 * the MCFG table is a near miss: it is not matched, and it gets no quirk,
 * until the identity of the variant is added after it has been verified on
 * hardware.
 */

#include <sys/param.h>
#include <sys/platform_quirks.h>

#include <arm64/ampere/altra/altra_platform.h>

const struct platform_entry altra_platform = {
	.match = {
		.kind = PMK_ACPI_OEM,
		.signature = "MCFG",
		.oem_id = ALTRA_MCFG_OEM_ID,
		.oem_table_id = ALTRA_MCFG_OEM_TABLE_ID,
		.oem_revision = ALTRA_MCFG_OEM_REVISION,
	},
	.name = ALTRA_NAME,
	.reference = ALTRA_REFERENCE,
};
PLATFORM_ENTRY(altra_platform);
