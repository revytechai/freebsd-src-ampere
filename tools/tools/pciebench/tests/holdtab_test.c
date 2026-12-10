/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The table of held BARs: add, ask, remove, and the limit. */

#include "check.h"
#include "../shared/holdtab.h"

#define	ROOM		2
#define	BAR_A		0x100000000ULL
#define	BAR_B		0x200000000ULL
#define	BAR_C		0x300000000ULL
#define	LEN_BIG		0x10000000ULL
#define	LEN_SMALL	0x2000000ULL

int
main(void)
{
	struct hold_entry t[ROOM] = { { 0 }, { 0 } };

	CHECK(!hold_has(t, ROOM, BAR_A, LEN_BIG));
	CHECK(hold_add(t, ROOM, BAR_A, LEN_BIG) == HOLD_ADDED);
	CHECK(hold_has(t, ROOM, BAR_A, LEN_BIG));
	/* The same range again is held already; the same start with another
	 * length is another range. */
	CHECK(hold_add(t, ROOM, BAR_A, LEN_BIG) == HOLD_PRESENT);
	CHECK(!hold_has(t, ROOM, BAR_A, LEN_SMALL));
	CHECK(hold_add(t, ROOM, BAR_B, LEN_SMALL) == HOLD_ADDED);
	/* The table is full: no room, and what is held is still held. */
	CHECK(hold_add(t, ROOM, BAR_C, LEN_SMALL) == HOLD_FULL);
	CHECK(hold_has(t, ROOM, BAR_A, LEN_BIG));
	CHECK(hold_has(t, ROOM, BAR_B, LEN_SMALL));
	/* A removed range is gone, its room is free, a range not held is said. */
	CHECK(hold_remove(t, ROOM, BAR_A, LEN_BIG) == HOLD_REMOVED);
	CHECK(!hold_has(t, ROOM, BAR_A, LEN_BIG));
	CHECK(hold_remove(t, ROOM, BAR_A, LEN_BIG) == HOLD_ABSENT);
	CHECK(hold_remove(t, ROOM, BAR_C, LEN_SMALL) == HOLD_ABSENT);
	CHECK(hold_add(t, ROOM, BAR_C, LEN_SMALL) == HOLD_ADDED);
	/* A table of no room holds nothing. */
	CHECK(hold_add(t, 0, BAR_A, LEN_BIG) == HOLD_FULL);
	return (CHECK_DONE());
}
