/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * A kernel without the alignment fixup panics on a misaligned access to a
 * Device mapping.  The module must issue none: every shape of every copy and
 * the unaligned loop are asked of the policy first.
 */

#include "check.h"
#include "../shared/copyshape.h"
#include "../shared/alignpolicy.h"

static const unsigned int win_offsets[] = {
	COPY_WINDOW_OFFSET_0, COPY_WINDOW_OFFSET_1, COPY_WINDOW_OFFSET_15,
};
static const unsigned int ram_offsets[] = {
	COPY_RAM_OFFSET_0, COPY_RAM_OFFSET_8,
};

int
main(void)
{
	/* No fixup: only the shape whose both ends are aligned is made. */
	for (size_t w = 0; w < 3; w++)
		for (size_t m = 0; m < 2; m++)
			CHECK(align_copy_allowed(ALIGN_FIXUP_ABSENT,
			    win_offsets[w], ram_offsets[m]) ==
			    (win_offsets[w] % COPY_ALIGN == 0 &&
			    ram_offsets[m] % COPY_ALIGN == 0));
	CHECK(align_copy_allowed(ALIGN_FIXUP_ABSENT, 0, 0));
	CHECK(!align_copy_allowed(ALIGN_FIXUP_ABSENT, 0, 8));
	CHECK(!align_copy_allowed(ALIGN_FIXUP_ABSENT, 1, 0));
	CHECK(!align_copy_allowed(ALIGN_FIXUP_ABSENT, 15, 8));
	CHECK(!align_unaligned_loop_allowed(ALIGN_FIXUP_ABSENT));
	/* With the fixup every shape is made, as before. */
	for (size_t w = 0; w < 3; w++)
		for (size_t m = 0; m < 2; m++)
			CHECK(align_copy_allowed(ALIGN_FIXUP_PRESENT,
			    win_offsets[w], ram_offsets[m]));
	CHECK(align_unaligned_loop_allowed(ALIGN_FIXUP_PRESENT));
	/* amd64: no counter, and no fixup needed; arm64: the counter says. */
	CHECK(align_state(1, 0) == ALIGN_FIXUP_PRESENT);
	CHECK(align_state(0, 1) == ALIGN_FIXUP_PRESENT);
	CHECK(align_state(0, 0) == ALIGN_FIXUP_ABSENT);
	CHECK(align_unaligned_loop_allowed(align_state(1, 0)));
	CHECK(!align_unaligned_loop_allowed(align_state(0, 0)));
	return (CHECK_DONE());
}
