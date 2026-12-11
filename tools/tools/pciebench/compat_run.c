/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The rows of one BAR, in the order of the document: the request, the
 * accesses, the paths that change a mapping, fork.
 */

#include <string.h>

#include "compat_internal.h"
#include "shared/writepat.h"

#define	COMPAT_WINDOWS_MIN	2

void
compat_run_bar(int fd, const struct compat_target *t, struct compat_bar *bar,
    bool counter)
{
	struct compat_ctx c = { .fd = fd, .t = t, .bar = bar, .span =
	    COMPAT_SPAN, .counter = counter };

	bar->sel = t->sel;
	bar->reg = t->reg;
	bar->length = t->length;
	if (t->length < COMPAT_WINDOWS_MIN * COMPAT_SPAN) {
		snprintf(bar->why, sizeof(bar->why), "the BAR is smaller than "
		    "%d windows of %ju bytes", COMPAT_WINDOWS_MIN,
		    (uintmax_t)COMPAT_SPAN);
		return;
	}
	c.win_off = write_window_offset(t->length, c.span);
	compat_rows_map(&c);
	compat_rows_access(&c);
	compat_rows_protect(&c);
	compat_rows_process(&c);
	bar->run = true;
}
