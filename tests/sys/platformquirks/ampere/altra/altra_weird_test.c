/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the Ampere Altra in the registry: random garbage that is
 * not the platform, whatever it says it is, and the identity and the rows of
 * the platform as data that must be right to be read.  The platform is
 * registered by the files of sys/arm64/ampere/altra/, which this program
 * links.
 */

#include <sys/param.h>

#include "weird_registry_checks.h"

/* Random garbage identities against the real registry: never a match. */
ATF_TC_WITHOUT_HEAD(altra_weird_garbage_identities);
ATF_TC_BODY(altra_weird_garbage_identities, tc)
{

	check_garbage_identities();
}

/*
 * The identities and the rows of the registry are data that must be right
 * to be read: the fields fill their width exactly (a shorter spelling
 * would not match its own platform, a longer one is cut), an identity names
 * a platform, a row is for a platform that is registered, asks only for
 * quirks that exist and says why, and an identity matches the identity
 * that is built from itself and nothing else.  Whatever is added later is
 * held to the same.
 */
ATF_TC_WITHOUT_HEAD(altra_weird_rows_of_the_registry);
ATF_TC_BODY(altra_weird_rows_of_the_registry, tc)
{

	check_registry();
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, altra_weird_garbage_identities);
	ATF_TP_ADD_TC(tp, altra_weird_rows_of_the_registry);
	return (atf_no_error());
}
