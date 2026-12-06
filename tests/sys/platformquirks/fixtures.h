/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the tests of the framework share: the made-up platform, and the
 * identities of the machines that the tests ask about.
 */

#ifndef	_FIXTURES_H_
#define	_FIXTURES_H_

#include <string.h>

#include <sys/platform_quirks.h>

#include "fixtures/fixture_platform.h"

/* The identity of the made-up platform, as its ACPI MCFG table describes it. */
static __inline void
fixture_identity(struct platform_identity *id)
{

	memset(id, 0, sizeof(*id));
	id->match.kind = PMK_ACPI_OEM;
	memcpy(id->match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	memcpy(id->match.oem_id, FIXTURE_MCFG_OEM_ID, PLATFORM_OEM_ID_SIZE);
	memcpy(id->match.oem_table_id, FIXTURE_MCFG_OEM_TABLE_ID,
	    PLATFORM_OEM_TABLE_ID_SIZE);
	id->match.oem_revision = FIXTURE_MCFG_OEM_REVISION;
}

/* The identity of the made-up platform, as its device tree describes it. */
static __inline void
fixture_fdt_identity(struct platform_identity *id)
{

	memset(id, 0, sizeof(*id));
	id->match.kind = PMK_FDT_COMPAT;
	strlcpy(id->match.compatible, FIXTURE_FDT_COMPATIBLE,
	    sizeof(id->match.compatible));
	id->compatible_len = strlen(id->match.compatible) + 1;
}

/*
 * The identity of the machine that a model of the decision looks at: on an
 * ACPI boot the MCFG table of the made-up platform, of a revision that is
 * not its own (a near miss), or of another machine; without ACPI a device
 * tree that no identity matches.
 */
static __inline void
fixture_machine_identity(struct platform_identity *id, int bus_is_acpi,
    int matched, int near_miss)
{

	memset(id, 0, sizeof(*id));
	if (!bus_is_acpi) {
		id->match.kind = PMK_FDT_COMPAT;
		strlcpy(id->match.compatible, FIXTURE_OTHER_FDT_COMPATIBLE,
		    sizeof(id->match.compatible));
		id->compatible_len = strlen(id->match.compatible) + 1;
		return;
	}
	id->match.kind = PMK_ACPI_OEM;
	memcpy(id->match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	if (matched || near_miss) {
		memcpy(id->match.oem_id, FIXTURE_MCFG_OEM_ID,
		    PLATFORM_OEM_ID_SIZE);
		memcpy(id->match.oem_table_id, FIXTURE_MCFG_OEM_TABLE_ID,
		    PLATFORM_OEM_TABLE_ID_SIZE);
		/* A revision that no identity has is a near miss. */
		id->match.oem_revision = matched ? FIXTURE_MCFG_OEM_REVISION :
		    FIXTURE_MCFG_OEM_REVISION + 1;
	} else {
		memcpy(id->match.oem_id, FIXTURE_OTHER_OEM_ID,
		    PLATFORM_OEM_ID_SIZE);
		memcpy(id->match.oem_table_id, FIXTURE_OTHER_OEM_TABLE_ID,
		    PLATFORM_OEM_TABLE_ID_SIZE);
	}
}

/*
 * The words of a knob of the tests: the value table that the tests of the
 * words and of the handlers read.
 */
#define	FIXTURE_KNOB_VALUES						\
	{ "auto",	PQ_VALUE_AUTO },				\
	{ "off",	PQ_VALUE_OFF },					\
	{ "on",		PQ_VALUE_ON },					\
	{ NULL,		PQ_VALUE_OFF }

#endif	/* _FIXTURES_H_ */
