/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Which accesses to a window the kernel module may make.  A kernel without the
 * alignment fixup (the series' align_fixups counter is absent) has no handler
 * for a misaligned access to a Device mapping and panics on one, so on such a
 * kernel the module makes only the accesses whose two ends are aligned, and the
 * rows of the others are "not run: no kernel alignment fixup": they stay 0 and
 * the module's misaligned_ok says 0.  Where the hardware serves a misaligned
 * access (amd64) the kernel has no counter and needs none: the state is
 * "present" there, whatever the counter says.
 */

#ifndef _PCIEBENCH_ALIGNPOLICY_H_
#define	_PCIEBENCH_ALIGNPOLICY_H_

#include "copyshape.h"

/* Does the kernel serve a misaligned access to a window? */
enum align_fixup {
	ALIGN_FIXUP_ABSENT = 0,
	ALIGN_FIXUP_PRESENT = 1,
};

/*
 * The state of a kernel: the hardware serves a misaligned access (amd64), or it
 * does not and then only a kernel with the fixup, which has its counter, does.
 */
static inline enum align_fixup
align_state(int hardware_serves, int counter_present)
{

	return (hardware_serves || counter_present ? ALIGN_FIXUP_PRESENT :
	    ALIGN_FIXUP_ABSENT);
}

/* May a copy at these offsets into the window and into the RAM be made? */
static inline int
align_copy_allowed(enum align_fixup fixup, unsigned int window_offset,
    unsigned int ram_offset)
{

	return (fixup == ALIGN_FIXUP_PRESENT ||
	    (window_offset % COPY_ALIGN == 0 && ram_offset % COPY_ALIGN == 0));
}

/* May the loop of loads at an unaligned address be run? */
static inline int
align_unaligned_loop_allowed(enum align_fixup fixup)
{

	return (fixup == ALIGN_FIXUP_PRESENT);
}

#endif	/* _PCIEBENCH_ALIGNPOLICY_H_ */
