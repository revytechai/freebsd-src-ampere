/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The shapes of the copies into and out of a window that the kit measures, for
 * the tool and the kernel module alike: how many bytes, at which offset into
 * the window, against which offset into the RAM buffer.  A copy whose two ends
 * sit at the same offset modulo sixteen is the one the C library or the kernel
 * serves with aligned accesses; one whose ends differ makes every access on
 * one side unaligned.
 */

#ifndef _PCIEBENCH_COPYSHAPE_H_
#define	_PCIEBENCH_COPYSHAPE_H_

/* The bytes of one copy: a page. */
#define	COPY_BYTES		4096
/* The alignment the wide accesses of the architecture need. */
#define	COPY_ALIGN		16

/* The offsets into the window that the copies of the kernel module start at. */
enum copy_window_offset {
	COPY_WINDOW_OFFSET_0 = 0,
	COPY_WINDOW_OFFSET_1 = 1,
	COPY_WINDOW_OFFSET_15 = 15,
};
/* The offsets into the RAM buffer. */
enum copy_ram_offset {
	COPY_RAM_OFFSET_0 = 0,
	COPY_RAM_OFFSET_8 = 8,
};

/* Do the two ends of a copy sit at the same place modulo the alignment? */
static inline int
copy_ends_match(unsigned int window_offset, unsigned int ram_offset)
{

	return (window_offset % COPY_ALIGN == ram_offset % COPY_ALIGN);
}

#endif	/* _PCIEBENCH_COPYSHAPE_H_ */
