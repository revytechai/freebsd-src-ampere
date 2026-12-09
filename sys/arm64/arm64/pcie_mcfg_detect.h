/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * How a platform recognises the machine from the identity of its MCFG table:
 * pure, so that it can be tested from userland.  A platform that registers
 * with pcie_platform.h and is told apart by the OEM ID and the OEM table ID of
 * that table gives its detection a source of the table and its own compare of
 * the two identifiers, and nothing else; see pcie_device_mappings(4).
 */

#ifndef	_ARM64_PCIE_MCFG_DETECT_H_
#define	_ARM64_PCIE_MCFG_DETECT_H_

#include <sys/types.h>

#include <arm64/include/acpica_machdep.h>

#include "pcie_platform.h"

/*
 * Why the machine cannot be told when the firmware's table cannot be read, in
 * words that name no platform and say where to look next.
 */
#define	ARM64_PCIE_MCFG_UNREADABLE	\
	"cannot read the MCFG table that the firmware lists, or the tables " \
	"that lead to it; look at the firmware's ACPI tables with acpidump(8)"

/* The verdict for a table that the firmware lists and that cannot be read. */
static __inline struct arm64_pcie_detection
arm64_pcie_mcfg_cannot_tell(void)
{
	struct arm64_pcie_detection d = { ARM64_PCIE_DETECT_UNKNOWN,
	    ARM64_PCIE_MCFG_UNREADABLE };

	return (d);
}

/*
 * How the table of the machine is looked up, mapped and read: the kernel
 * passes its own functions, a test passes fakes, so that the whole path from
 * the lookup to the verdict runs in a test.
 */
struct arm64_pcie_mcfg_source {
	const char	*signature;	/* the signature of the table */
	enum acpi_table_lookup (*lookup)(const char *sig, uint64_t *pa);
	void		*(*map)(uint64_t pa, const char *sig);
	void		(*unmap)(void *table);
	/* The OEM ID and the OEM table ID of a table that was mapped. */
	void		(*ids)(const void *table, const char **oem_id,
			    const char **oem_table_id);
};

/*
 * Is the table with these identifiers the platform's?  The two identifiers are
 * fields of fixed width that are not terminated (see struct
 * arm64_pcie_bridge_id).
 */
typedef bool (*arm64_pcie_mcfg_match_t)(const char *oem_id,
    const char *oem_table_id);

/*
 * What the MCFG table of the machine says about it: no table at all is not
 * the platform's machine; a table that the firmware lists and that cannot be
 * looked up, or mapped, is neither the platform's nor known not to be, and the
 * verdict says so with the reason; a table that was read is the platform's, as
 * "match" says, or it is not.  A table that was mapped is unmapped, once.
 */
static __inline struct arm64_pcie_detection
arm64_pcie_mcfg_detect_from(const struct arm64_pcie_mcfg_source *src,
    arm64_pcie_mcfg_match_t match)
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
		return (arm64_pcie_mcfg_cannot_tell());
	}
	table = src->map(pa, src->signature);
	if (table == NULL)
		return (arm64_pcie_mcfg_cannot_tell());
	src->ids(table, &oem_id, &oem_table_id);
	if (match(oem_id, oem_table_id))
		d.verdict = ARM64_PCIE_DETECT_YES;
	src->unmap(table);
	return (d);
}

#endif	/* _ARM64_PCIE_MCFG_DETECT_H_ */
