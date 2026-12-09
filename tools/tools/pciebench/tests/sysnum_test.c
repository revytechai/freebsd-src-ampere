/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The number out of a sysctl of one, four or eight bytes. */

#include <string.h>

#include "check.h"
#include "../shared/sysnum.h"

int
main(void)
{
	uint64_t raw, out = 99;
	uint8_t b = 1;
	uint32_t w = 0x01020304;
	uint64_t q = 0x1122334455667788ULL;

	raw = 0;
	memcpy(&raw, &b, sizeof(b));
	CHECK(sysctl_number(&raw, sizeof(b), &out) && out == 1);
	raw = 0;
	memcpy(&raw, &w, sizeof(w));
	CHECK(sysctl_number(&raw, sizeof(w), &out) && out == 0x01020304);
	CHECK(sysctl_number(&q, sizeof(q), &out) && out == q);
	/* Any other length is not a number. */
	out = 99;
	CHECK(!sysctl_number(&q, 0, &out));
	CHECK(!sysctl_number(&q, 2, &out));
	CHECK(!sysctl_number(&q, 3, &out));
	CHECK(!sysctl_number(&q, 16, &out));
	CHECK(out == 99);
	return (CHECK_DONE());
}
