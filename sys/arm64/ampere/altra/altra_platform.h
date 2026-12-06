/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The Ampere Altra: how the platform is recognised, what it is called, and
 * the erratum reference that its quirks give.  The identity is registered
 * by altra_platform.c; the rows of quirks of the platform, one file for
 * each domain, point to it.
 */

#ifndef	_ARM64_AMPERE_ALTRA_ALTRA_PLATFORM_H_
#define	_ARM64_AMPERE_ALTRA_ALTRA_PLATFORM_H_

#include <sys/platform_quirks.h>

/*
 * The identity: the header of the MCFG table, over the full width of each
 * field, space padded as the table is.
 */
#define	ALTRA_MCFG_OEM_ID		"Ampere"
#define	ALTRA_MCFG_OEM_TABLE_ID		"Altra   "
#define	ALTRA_MCFG_OEM_REVISION		1

#define	ALTRA_NAME			"Ampere Altra"
#define	ALTRA_REFERENCE			"Ampere Altra erratum 82288 (PCIE_65)"

/* The identity of the Altra, for the rows of its quirks. */
extern const struct platform_entry altra_platform;

#endif	/* _ARM64_AMPERE_ALTRA_ALTRA_PLATFORM_H_ */
