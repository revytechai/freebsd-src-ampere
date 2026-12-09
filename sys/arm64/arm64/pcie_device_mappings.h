/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The memory attribute policy of the Device mappings of PCIe windows: pure,
 * so that it can be tested from userland.  See ampere_altra(4).
 */

#ifndef	_ARM64_PCIE_DEVICE_MAPPINGS_H_
#define	_ARM64_PCIE_DEVICE_MAPPINGS_H_

#include <sys/types.h>

/* The scope enum is in md_var.h; one file for the kernel and the tests. */
#include "../include/md_var.h"

/* A platform that needs the Device mappings registers with this. */
#include "pcie_device_platform.h"

/* The values of machdep.pcie_device_mappings.enable. */
enum arm64_pcie_enable {
	ARM64_PCIE_ENABLE_AUTO = -1,	/* on where the machine needs it */
	ARM64_PCIE_ENABLE_OFF = 0,	/* never */
	ARM64_PCIE_ENABLE_ON = 1	/* always */
};

/*
 * The values that the knob accepts, as a sysctl shows them: a value, then its
 * word.  Anything else is taken for auto, and the knob is set to auto.
 */
#define	ARM64_PCIE_ENABLE_VALUES	"-1 auto, 0 off, 1 on"

/* Is this one of the values of the knob? */
static __inline bool
arm64_pcie_enable_known(int enable)
{

	return (enable == ARM64_PCIE_ENABLE_AUTO ||
	    enable == ARM64_PCIE_ENABLE_OFF || enable == ARM64_PCIE_ENABLE_ON);
}

/* The name of the loader tunable of the knob. */
#define	ARM64_PCIE_ENABLE_TUNABLE	"machdep.pcie_device_mappings.enable"

/*
 * The console line of a machine whose platforms could not tell whether it
 * needs the Device mappings: the argument is the reason, in words of the
 * platform that name no platform.
 */
#define	ARM64_PCIE_UNKNOWN_FMT	\
	"Device mappings of PCIe windows: cannot tell whether this machine " \
	"needs them: %s; they stay off, set " ARM64_PCIE_ENABLE_TUNABLE \
	"=\"1\" in /boot/loader.conf to force them on; see " \
	ARM64_PCIE_MAPPINGS_DOC "\n"

/* What the knob and the machine come to. */
struct arm64_pcie_resolved {
	bool	active;		/* the Device mappings are in effect */
	bool	refused;	/* "off" was asked for and is not allowed */
	bool	unknown;	/* the knob holds a value that is not on the list */
	int	enable;		/* the value of the knob in effect */
};

/* Does [pa, pa + size) overlap [start, end)?  Overflow-safe. */
static __inline bool
arm64_pcie_overlap(uint64_t pa, uint64_t size, uint64_t start, uint64_t end)
{

	if (size == 0 || start >= end)
		return (false);
	return (pa < end && (pa >= start || size > start - pa));
}

/* The words of one range of the RAM map: its start, then its end. */
#define	ARM64_PCIE_RAM_RANGE_WORDS	2

/* Does [pa, pa + size) overlap RAM?  "ram" is nram start/end pairs. */
static __inline bool
arm64_pcie_in_ram(uint64_t pa, uint64_t size, const uint64_t *ram, u_int nram)
{
	u_int i;

	for (i = 0; i + ARM64_PCIE_RAM_RANGE_WORDS <= nram;
	    i += ARM64_PCIE_RAM_RANGE_WORDS)
		if (arm64_pcie_overlap(pa, size, ram[i], ram[i + 1]))
			return (true);
	return (false);
}

/*
 * The attribute of a mapping asked for with "attr", where the Device
 * mappings are in effect.  A mapping of RAM is never changed.
 */
static __inline int
arm64_pcie_memattr_policy(enum arm64_pcie_map_scope scope, int attr,
    bool in_ram, int uc, int wc, int dev)
{

	if (in_ram)
		return (attr);
	switch (scope) {
	case ARM64_PCIE_MAP_KERNEL:
		return (attr == uc || attr == wc ? dev : attr);
	case ARM64_PCIE_MAP_USER:
		return (attr == dev || attr == wc ? uc : attr);
	case ARM64_PCIE_MAP_VMAP:
		return (attr == wc ? uc : attr);
	}
	return (attr);
}

/* What the knob and the detection of the machine come to. */
static __inline struct arm64_pcie_resolved
arm64_pcie_device_mappings_resolve(bool detected, int enable)
{
	struct arm64_pcie_resolved r;

	r.active = detected || enable == ARM64_PCIE_ENABLE_ON;
	r.refused = detected && enable == ARM64_PCIE_ENABLE_OFF;
	r.unknown = !arm64_pcie_enable_known(enable);
	/*
	 * The value in effect: a value that is not on the list is taken for
	 * auto, and off that is refused leaves the mappings on.
	 */
	r.enable = r.unknown ? ARM64_PCIE_ENABLE_AUTO : enable;
	if (r.refused)
		r.enable = ARM64_PCIE_ENABLE_ON;
	return (r);
}

#endif	/* _ARM64_PCIE_DEVICE_MAPPINGS_H_ */
