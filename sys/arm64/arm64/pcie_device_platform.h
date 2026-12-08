/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The registration of a platform that needs the Device mappings of PCIe
 * windows: pure, so that it can be tested from userland.  The policy that
 * asks the platforms is in pcie_device_mappings.h; see ampere_altra(4).
 */

#ifndef	_ARM64_PCIE_DEVICE_PLATFORM_H_
#define	_ARM64_PCIE_DEVICE_PLATFORM_H_

#include <sys/types.h>
#include <sys/linker_set.h>

/*
 * A platform that needs the Device mappings.  Its file registers one of these
 * with ARM64_PCIE_PLATFORM(); the policy asks each one if the machine is its
 * own, and names none of them.
 */
struct arm64_pcie_platform {
	const char	*name;		/* what the console calls it */
	const char	*knob_doc;	/* where the manual describes the knob */
	bool		(*detect)(void); /* is this machine the platform? */
};

SET_DECLARE(arm64_pcie_platforms, const struct arm64_pcie_platform);
#define	ARM64_PCIE_PLATFORM(platform)	\
	DATA_SET(arm64_pcie_platforms, platform)

/* The registered platform that claims this machine, or NULL if none does. */
static __inline const struct arm64_pcie_platform *
arm64_pcie_platform_detect(void)
{
	const struct arm64_pcie_platform **p;

	SET_FOREACH(p, arm64_pcie_platforms)
		if ((*p)->detect())
			return (*p);
	return (NULL);
}

#endif	/* _ARM64_PCIE_DEVICE_PLATFORM_H_ */
