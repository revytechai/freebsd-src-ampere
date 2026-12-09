/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* A check that counts: a failing check prints where, and the exit says it. */

#ifndef _PCIEBENCH_CHECK_H_
#define	_PCIEBENCH_CHECK_H_

#include <math.h>
#include <stdio.h>
#include <string.h>

static int check_failures;

#define	CHECK(cond) do {						\
	if (!(cond)) {							\
		printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);	\
		check_failures++;					\
	}								\
} while (0)

#define	CHECK_STR(got, want) do {					\
	if (strcmp((got), (want)) != 0) {				\
		printf("FAIL %s:%d: got \"%s\", want \"%s\"\n",		\
		    __FILE__, __LINE__, (got), (want));			\
		check_failures++;					\
	}								\
} while (0)

#define	CHECK_NEAR(got, want) do {					\
	if (fabs((got) - (want)) > 1e-9) {				\
		printf("FAIL %s:%d: got %g, want %g\n",			\
		    __FILE__, __LINE__, (double)(got), (double)(want));	\
		check_failures++;					\
	}								\
} while (0)

#define	CHECK_DONE() (check_failures == 0 ? (puts("ok"), 0) : 1)

#endif	/* _PCIEBENCH_CHECK_H_ */
