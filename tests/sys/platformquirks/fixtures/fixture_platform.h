/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * A made-up platform for the tests of the framework: two identities (an
 * ACPI one and a device tree one) and one row of quirks, registered in
 * the same way as the files of a real platform are.  It names no real
 * vendor, so that the tests of the framework show that nothing in it is
 * specific to a platform.
 */

#ifndef	_FIXTURE_PLATFORM_H_
#define	_FIXTURE_PLATFORM_H_

#include <sys/platform_quirks.h>

#define	FIXTURE_NAME			"Fixture Board"
#define	FIXTURE_REFERENCE		"Fixture erratum 1"
#define	FIXTURE_MCFG_OEM_ID		"Fixtur"
#define	FIXTURE_MCFG_OEM_TABLE_ID	"Board   "
#define	FIXTURE_MCFG_OEM_REVISION	1
/* A machine that is not the platform, nor a near miss of it. */
#define	FIXTURE_OTHER_OEM_ID		"Other "
#define	FIXTURE_OTHER_OEM_TABLE_ID	"Thing   "
#define	FIXTURE_OTHER_FDT_COMPATIBLE	"other,board"

#define	FIXTURE_FDT_NAME		"Fixture Board (device tree)"
#define	FIXTURE_FDT_COMPATIBLE		"fixture,board"

/* The quirks of the row of the fixture. */
#define	FIXTURE_FLAGS	(PQ_PCIE_ECAM_32BIT_READS | PQ_PCIE_DEVICE_MAPPINGS | \
			    PQ_ALIGN_FIXUP)

extern const struct platform_entry fixture_acpi_platform;
extern const struct platform_entry fixture_fdt_platform;
extern const struct platform_quirk_entry fixture_quirks;

#endif	/* _FIXTURE_PLATFORM_H_ */
