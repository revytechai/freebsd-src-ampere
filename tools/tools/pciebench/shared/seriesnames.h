/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The names of the sysctls of the Device mappings of PCIe windows, for the
 * tool and the kernel module alike.  The kernel that has them in the
 * platform-independent layer calls the node hw.pci.device_mappings; the one that
 * had them under the architecture called it machdep.pcie_device_mappings.  The
 * new name is tried first and the old one is the fallback, so that one kit
 * measures both.
 */

#ifndef _PCIEBENCH_SERIESNAMES_H_
#define	_PCIEBENCH_SERIESNAMES_H_

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <sys/types.h>
#include <sys/sysctl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "sysnum.h"
#endif

#define	SERIES_PREFIX_NEW	"hw.pci.device_mappings"
#define	SERIES_PREFIX_OLD	"machdep.pcie_device_mappings"
/* The number of prefixes: the new name first, then the old. */
#define	SERIES_PREFIXES		2
/* The room for a prefix and a suffix, with the dot between them. */
#define	SERIES_NAME_MAX		96

/* Prefix number which as "prefix.suffix"; false if there is none or no room. */
static inline bool
series_name(char *buf, size_t len, size_t which, const char *suffix)
{
	static const char *const prefix[SERIES_PREFIXES] = {
		SERIES_PREFIX_NEW, SERIES_PREFIX_OLD,
	};
	int n;

	if (which >= SERIES_PREFIXES)
		return (false);
	n = snprintf(buf, len, "%s.%s", prefix[which], suffix);
	return (n > 0 && (size_t)n < len);
}

/*
 * The first prefix whose name for suffix exists, as its number, with the name in
 * buf; -1 if none does.  exists is NULL to take the first.
 */
static inline int
series_first(char *buf, size_t len, const char *suffix,
    bool (*exists)(const char *name))
{

	for (size_t which = 0; which < SERIES_PREFIXES; which++)
		if (series_name(buf, len, which, suffix) &&
		    (exists == NULL || exists(buf)))
			return ((int)which);
	return (-1);
}

#ifndef _KERNEL
/*
 * The number of the first sysctl of the series named by suffix, if one exists:
 * the count of the accesses a kernel served at EL0 is read this way.
 */
static inline bool
series_sysctl_number(const char *suffix, uint64_t *out)
{
	char name[SERIES_NAME_MAX];
	uint64_t raw = 0;
	size_t len;

	for (size_t which = 0; which < SERIES_PREFIXES; which++) {
		if (!series_name(name, sizeof(name), which, suffix))
			continue;
		len = sizeof(raw);
		if (sysctlbyname(name, &raw, &len, NULL, 0) == 0)
			return (sysctl_number(&raw, len, out));
	}
	return (false);
}
#endif	/* !_KERNEL */

#endif	/* _PCIEBENCH_SERIESNAMES_H_ */
