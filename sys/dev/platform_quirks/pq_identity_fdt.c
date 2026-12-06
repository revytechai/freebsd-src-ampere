/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The identity of the platform on a boot without ACPI: the "compatible"
 * property of the root node of the device tree.
 */

#include "opt_platform.h"

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/platform_quirks.h>

#ifdef FDT
#include <dev/ofw/openfirm.h>
#endif

int
platform_identity_fdt(struct platform_identity *id)
{
#ifdef FDT
	phandle_t root;
	ssize_t len;

	root = OF_peer(0);
	if (root == 0) {
		/*
		 * There is no device tree: the platform cannot be told
		 * apart, so the decision fails safe.
		 */
		return (PQ_LOOKUP_FAILED);
	}
	len = OF_getprop(root, "compatible", id->match.compatible,
	    sizeof(id->match.compatible) - 1);
	if (len < 0)
		/* No such property: there is no identity to match. */
		return (PQ_LOOKUP_ABSENT);
	if (len >= (ssize_t)sizeof(id->match.compatible)) {
		/*
		 * A property that does not fit cannot be read to the end:
		 * the identity is unknown, not the identity of another
		 * machine.
		 */
		return (PQ_LOOKUP_FAILED);
	}
	id->match.compatible[len] = '\0';
	id->compatible_len = len;
	id->match.kind = PMK_FDT_COMPAT;
	return (PQ_LOOKUP_FOUND);
#else
	return (PQ_LOOKUP_ABSENT);
#endif
}
