/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The names of the series' sysctls: the new node first, the old as fallback. */

#include "check.h"
#include "../shared/seriesnames.h"

#define	NAME_ROOM	96
#define	NEW_AND_OLD	2
#define	SHORT_ROOM	12

int
main(void)
{
	char name[NAME_ROOM], small[SHORT_ROOM];

	CHECK(SERIES_PREFIXES == NEW_AND_OLD);
	CHECK(series_name(name, sizeof(name), 0, "active"));
	CHECK_STR(name, "hw.pci.device_mappings.active");
	CHECK(series_name(name, sizeof(name), 1, "active"));
	CHECK_STR(name, "machdep.pcie_device_mappings.active");
	/* No third prefix, and a name that does not fit is no name. */
	CHECK(!series_name(name, sizeof(name), SERIES_PREFIXES, "active"));
	CHECK(!series_name(small, sizeof(small), 0, "active"));
	/* The first that the check accepts wins, the new one before the old. */
	CHECK(series_first(name, sizeof(name), "enable", NULL) == 0);
	CHECK_STR(name, "hw.pci.device_mappings.enable");
	return (CHECK_DONE());
}
