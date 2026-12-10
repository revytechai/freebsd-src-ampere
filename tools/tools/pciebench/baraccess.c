/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The request flag of a mapping that can be written through.  It is named here
 * and nowhere else of the code that only reads: a mapping that can write is not
 * a store, and the files that read ask for one by its access.
 */

#include <sys/types.h>
#include <sys/pciio.h>

#include "pciebench.h"

int
bar_access_flags(enum map_access access)
{

	return (access == MAP_ACCESS_READ_WRITE ? PCIIO_BAR_MMAP_RW : 0);
}
