/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The identity and the properties of the Ampere Altra, and how the machine is
 * recognised from its MCFG table: pure, so that it can be tested from
 * userland.  See ampere_altra(4).
 */

#ifndef	_ARM64_AMPERE_ALTRA_ALTRA_MCFG_H_
#define	_ARM64_AMPERE_ALTRA_ALTRA_MCFG_H_

#include <sys/types.h>

#include <arm64/include/acpica_machdep.h>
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

/* Why the machine cannot be told: the firmware's table cannot be read. */
#define	AMPERE_ALTRA_MCFG_UNREADABLE	\
	"cannot read the MCFG table that the firmware lists, or the tables " \
	"that lead to it; check the firmware's ACPI tables"

/* The verdict for a table that the firmware lists and that cannot be read. */
static __inline struct arm64_pcie_detection
altra_mcfg_cannot_tell(void)
{
	struct arm64_pcie_detection d = { ARM64_PCIE_DETECT_UNKNOWN,
	    AMPERE_ALTRA_MCFG_UNREADABLE };

	return (d);
}

/*
 * How the table of the machine is looked up, mapped and read: the kernel
 * passes its own functions, a test passes fakes, so that the whole path from
 * the lookup to the verdict runs in a test.
 */
struct altra_mcfg_source {
	const char	*signature;	/* the signature of the table */
	enum acpi_table_lookup (*lookup)(const char *sig, uint64_t *pa);
	void		*(*map)(uint64_t pa, const char *sig);
	void		(*unmap)(void *table);
	/* The OEM ID and the OEM table ID of a table that was mapped. */
	void		(*ids)(const void *table, const char **oem_id,
			    const char **oem_table_id);
};

/*
 * What the MCFG table of the machine says about it: no table at all is no
 * Altra; a table that the firmware lists and that cannot be looked up, or
 * mapped, is neither an Altra nor known not to be one, and the verdict says
 * so with the reason; a table that was read is the Altra's or it is not.  A
 * table that was mapped is unmapped, once.
 */
static __inline struct arm64_pcie_detection
altra_mcfg_detect_from(const struct altra_mcfg_source *src)
{
	struct arm64_pcie_detection d = { ARM64_PCIE_DETECT_NO, NULL };
	const char *oem_id, *oem_table_id;
	void *table;
	uint64_t pa = 0;

	switch (src->lookup(src->signature, &pa)) {
	case ACPI_TABLE_LOOKUP_ABSENT:
		return (d);
	case ACPI_TABLE_LOOKUP_FOUND:
		break;
	case ACPI_TABLE_LOOKUP_UNREADABLE:
	default:
		/* An answer that is not one of the three is not an answer. */
		return (altra_mcfg_cannot_tell());
	}
	table = src->map(pa, src->signature);
	if (table == NULL)
		return (altra_mcfg_cannot_tell());
	src->ids(table, &oem_id, &oem_table_id);
	if (ampere_altra_match(oem_id, oem_table_id))
		d.verdict = ARM64_PCIE_DETECT_YES;
	src->unmap(table);
	return (d);
}

#endif	/* _ARM64_AMPERE_ALTRA_ALTRA_MCFG_H_ */
