/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * A sysctl that is a number is of one, four or eight bytes (a bool, an int, a
 * 64-bit count); the tool and the kernel module read each into a buffer of
 * eight bytes and take the number from as many bytes as the kernel gave.
 */

#ifndef _PCIEBENCH_SYSNUM_H_
#define	_PCIEBENCH_SYSNUM_H_

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#endif

/* The number in the first len bytes of raw; false for any other length. */
static inline bool
sysctl_number(const uint64_t *raw, size_t len, uint64_t *out)
{
	uint32_t v32;
	uint8_t v8;

	switch (len) {
	case sizeof(v8):
		memcpy(&v8, raw, sizeof(v8));
		*out = v8;
		return (true);
	case sizeof(v32):
		memcpy(&v32, raw, sizeof(v32));
		*out = v32;
		return (true);
	case sizeof(*raw):
		*out = *raw;
		return (true);
	default:
		return (false);
	}
}

#endif	/* _PCIEBENCH_SYSNUM_H_ */
