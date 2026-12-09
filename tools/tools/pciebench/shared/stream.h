/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The streaming read of a window, for the tool and the kernel module alike:
 * aligned eight-byte loads in address order.  The loads are volatile, so the
 * compiler keeps every one of them, and the sum is returned only so that a
 * caller has something to keep.
 */

#ifndef _PCIEBENCH_STREAM_H_
#define	_PCIEBENCH_STREAM_H_

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <stddef.h>
#include <stdint.h>
#endif

/* The loads per iteration of the loop. */
#define	STREAM_UNROLL		8
/* A load is eight bytes, aligned to eight bytes. */
#define	STREAM_LOAD_BYTES	sizeof(uint64_t)

static inline uint64_t
stream_sum(const volatile uint64_t *p, size_t words)
{
	uint64_t s = 0;

	for (size_t i = 0; i + STREAM_UNROLL <= words; i += STREAM_UNROLL) {
		s += p[i];
		s ^= p[i + 1];
		s += p[i + 2];
		s ^= p[i + 3];
		s += p[i + 4];
		s ^= p[i + 5];
		s += p[i + 6];
		s ^= p[i + 7];
	}
	return (s);
}

#endif	/* _PCIEBENCH_STREAM_H_ */
