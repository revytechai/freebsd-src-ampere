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

/* The manual page that describes the Device mappings and their knob. */
#define	ARM64_PCIE_MAPPINGS_DOC	"ampere_altra(4)"

/* What the detection of a platform comes to. */
enum arm64_pcie_detect {
	ARM64_PCIE_DETECT_NO = 0,	/* the machine is not the platform's */
	ARM64_PCIE_DETECT_YES,		/* the machine is the platform's */
	ARM64_PCIE_DETECT_UNKNOWN	/* the platform could not tell */
};

/*
 * The answer of the detection of a platform.  Where it could not tell, the
 * reason is in words that name no platform, and the console says it.
 */
struct arm64_pcie_detection {
	enum arm64_pcie_detect	verdict;
	const char		*reason;	/* set with UNKNOWN only */
};

/*
 * A platform that needs the Device mappings.  Its file registers one of these
 * with ARM64_PCIE_PLATFORM(); the policy asks each one if the machine is its
 * own, and names none of them.
 */
struct arm64_pcie_platform {
	const char	*name;		/* what the console calls it */
	/* Is this machine the platform? */
	struct arm64_pcie_detection (*detect)(void);
};

SET_DECLARE(arm64_pcie_platforms, const struct arm64_pcie_platform);
#define	ARM64_PCIE_PLATFORM(platform)	\
	DATA_SET(arm64_pcie_platforms, platform)

/*
 * The registered platform that claims this machine, or NULL if none does.  If
 * none does and a platform could not tell, "*unknown" (where it is not NULL) is
 * the reason of the first one that could not; otherwise it is NULL.
 */
static __inline const struct arm64_pcie_platform *
arm64_pcie_platform_detect(const char **unknown)
{
	const struct arm64_pcie_platform **p;
	struct arm64_pcie_detection d;
	const char *reason = NULL;

	SET_FOREACH(p, arm64_pcie_platforms) {
		d = (*p)->detect();
		if (d.verdict == ARM64_PCIE_DETECT_YES) {
			if (unknown != NULL)
				*unknown = NULL;
			return (*p);
		}
		if (d.verdict == ARM64_PCIE_DETECT_UNKNOWN && reason == NULL)
			reason = d.reason;
	}
	if (unknown != NULL)
		*unknown = reason;
	return (NULL);
}

#endif	/* _ARM64_PCIE_DEVICE_PLATFORM_H_ */
