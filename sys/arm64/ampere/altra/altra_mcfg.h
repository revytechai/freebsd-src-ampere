/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The identity and the properties of the Ampere Altra: pure, so that it can be
 * tested from userland.  The machine is recognised from its MCFG table by the
 * framework (pcie_mcfg_detect.h), which is given the compare of the identity
 * below.  See ampere_altra(4).
 */

#ifndef	_ARM64_AMPERE_ALTRA_ALTRA_MCFG_H_
#define	_ARM64_AMPERE_ALTRA_ALTRA_MCFG_H_

#include <sys/types.h>

#include <arm64/arm64/pcie_platform.h>

/* What the console calls the platform. */
#define	AMPERE_ALTRA_NAME		"Ampere Altra"

/* The OEM ID of the MCFG table of the Altra, at its full width. */
#define	AMPERE_ALTRA_MCFG_OEM_ID	"Ampere"
/* The OEM table ID of the MCFG table of the Altra, padded to its width. */
#define	AMPERE_ALTRA_MCFG_OEM_TABLE_ID	"Altra   "

/*
 * What every host bridge of the Altra needs: the aligned dword read of its
 * configuration space, and Device mappings of its windows.
 */
#define	AMPERE_ALTRA_BRIDGE_PROPS	\
	{ .ecam_read = PCIE_ECAM_MODE_ALIGNED_DWORD,	\
	  .windows = ARM64_PCIE_WINDOWS_DEVICE }

/* The identity is the whole of the two fields: no padding is left to chance. */
_Static_assert(sizeof(AMPERE_ALTRA_MCFG_OEM_ID) - 1 == ARM64_PCIE_OEM_ID_SIZE,
    "the OEM ID of the Altra must fill its field");
_Static_assert(sizeof(AMPERE_ALTRA_MCFG_OEM_TABLE_ID) - 1 ==
    ARM64_PCIE_OEM_TABLE_ID_SIZE,
    "the OEM table ID of the Altra must fill its field");

/* Is this the MCFG header of an Altra?  The OEM revision is not looked at. */
static __inline bool
ampere_altra_match(const char *oem_id, const char *oem_table_id)
{

	return (__builtin_memcmp(oem_id, AMPERE_ALTRA_MCFG_OEM_ID,
	    ARM64_PCIE_OEM_ID_SIZE) == 0 &&
	    __builtin_memcmp(oem_table_id, AMPERE_ALTRA_MCFG_OEM_TABLE_ID,
	    ARM64_PCIE_OEM_TABLE_ID_SIZE) == 0);
}

/*
 * Is this host bridge one of the Altra's?  Every bridge that the table of the
 * Altra describes is, whatever its segment and bus range, and no other is:
 * the table's identity is the whole of the claim, so any number of
 * allocations of the table, in any number of segments, are covered.
 */
static __inline bool
ampere_altra_claims_bridge(const struct arm64_pcie_bridge_id *id)
{

	return (ampere_altra_match(id->oem_id, id->oem_table_id));
}

/*
 * The platform as it registers, but for its detection of the machine, which
 * only the kernel has: its name, which bridges it claims, and what each needs.
 * The file that registers the platform and a test that registers a platform
 * of its own both take these fields from here, so one that is dropped from
 * here, or from the properties, fails the test.
 */
#define	AMPERE_ALTRA_PLATFORM_FIELDS	\
	.name = AMPERE_ALTRA_NAME,	\
	.claims_bridge = ampere_altra_claims_bridge,	\
	.props = AMPERE_ALTRA_BRIDGE_PROPS

#endif	/* _ARM64_AMPERE_ALTRA_ALTRA_MCFG_H_ */
