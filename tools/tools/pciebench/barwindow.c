/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Two small questions that the checks after a write ask of a second mapping of
 * the window: does it hold the last window, and what to tell the user about a
 * mapping the kernel refused.
 */

#include <sys/types.h>
#include <sys/pciio.h>

#include <errno.h>

#include "pciebench.h"
#include "shared/writepat.h"

bool
bar_map_holds_window(const struct pci_bar_mmap *pbm, const struct bar *bar,
    uint64_t span)
{

	return (pbm->pbm_bar_off + write_window_offset(bar->length, span) +
	    span <= pbm->pbm_map_length);
}

const char *
bar_refusal_hint(int err)
{

	return (err == EPERM || err == EACCES ? " (run as root)" : "");
}
