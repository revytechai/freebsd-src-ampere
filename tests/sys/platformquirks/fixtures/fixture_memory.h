/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The device windows of the made-up platform of the tests of the memory
 * domain: below 2 GiB, and two high windows.  The row that carries them is
 * fixture_memory.c.
 */

#ifndef	_FIXTURE_MEMORY_H_
#define	_FIXTURE_MEMORY_H_

#include <sys/platform_quirks.h>

#define	FIXTURE_WINDOW_LOW_END		0x80000000UL
#define	FIXTURE_WINDOW_HIGH0_START	0x200000000000UL
#define	FIXTURE_WINDOW_HIGH0_END	0x400000000000UL
#define	FIXTURE_WINDOW_HIGH1_START	0x600000000000UL
#define	FIXTURE_WINDOW_HIGH1_END	0x800000000000UL

extern const struct platform_quirk_entry fixture_memory;

#endif	/* _FIXTURE_MEMORY_H_ */
