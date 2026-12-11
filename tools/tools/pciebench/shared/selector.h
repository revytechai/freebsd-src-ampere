/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The reading of a device selector, for the tool and the kernel module alike:
 * "domain:bus:slot:function", four decimal fields.
 */

#ifndef _PCIEBENCH_SELECTOR_H_
#define	_PCIEBENCH_SELECTOR_H_

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#endif

/* A selector is four decimal fields. */
#define	SEL_FIELDS	4
#define	SEL_BUS_MAX	255
#define	SEL_SLOT_MAX	31
#define	SEL_FUNC_MAX	7

/* Write a selector as "domain:bus:slot:function". */
static inline void
sel_fields_format(uint32_t domain, uint8_t bus, uint8_t slot, uint8_t func,
    char *buf, size_t len)
{

	snprintf(buf, len, "%u:%u:%u:%u", (unsigned)domain, (unsigned)bus,
	    (unsigned)slot, (unsigned)func);
}

/* Read a selector; false if it is not four decimal fields within range. */
static inline bool
sel_fields_parse(const char *s, uint32_t *domain, uint8_t *bus, uint8_t *slot,
    uint8_t *func)
{
	unsigned long f[SEL_FIELDS];
	char *end;

	if (s == NULL)
		return (false);
	for (int i = 0; i < SEL_FIELDS; i++) {
		if (*s < '0' || *s > '9')
			return (false);
		f[i] = strtoul(s, &end, 10);
		if (*end != (i == SEL_FIELDS - 1 ? '\0' : ':'))
			return (false);
		s = end + (i == SEL_FIELDS - 1 ? 0 : 1);
	}
	if (f[0] > UINT32_MAX || f[1] > SEL_BUS_MAX || f[2] > SEL_SLOT_MAX ||
	    f[3] > SEL_FUNC_MAX)
		return (false);
	*domain = (uint32_t)f[0];
	*bus = (uint8_t)f[1];
	*slot = (uint8_t)f[2];
	*func = (uint8_t)f[3];
	return (true);
}

#endif	/* _PCIEBENCH_SELECTOR_H_ */
