/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The quirk of the PCIe host bridge of the Ampere Altra: the narrow reads
 * of its PCIe configuration space return wrong data, so the space is read as
 * aligned 32-bit reads, and the bytes that are wanted are taken out of the
 * dword (pci_host_generic).
 */

#include <sys/param.h>
#include <sys/platform_quirks.h>

#include <arm64/ampere/altra/altra_platform.h>

static const struct platform_quirk_entry altra_pcie_host = {
	.platform = &altra_platform,
	.flags = PQ_PCIE_ECAM_32BIT_READS,
	.reference = ALTRA_REFERENCE,
};
PLATFORM_QUIRK_ENTRY(altra_pcie_host);
