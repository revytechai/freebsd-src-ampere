/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/* The one place where a configuration register is read through /dev/pci. */

#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/pciio.h>

#include "devlist.h"

bool
pci_cfg_read(int fd, const struct pcisel *sel, int reg, int width,
    uint32_t *out)
{
	struct pci_io io = { .pi_sel = *sel, .pi_reg = reg,
	    .pi_width = width };

	if (ioctl(fd, PCIOCREAD, &io) != 0)
		return (false);
	*out = io.pi_data;
	return (true);
}
