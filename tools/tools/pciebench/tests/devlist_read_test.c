/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The reading of the device list when the list changes under it.  The test
 * brings its own ioctl(), which the linker takes before the library's, and
 * answers PCIOCGETCONF as the kernel does: the devices, or "the list changed".
 */

#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/pciio.h>

#include <errno.h>
#include <stdarg.h>
#include <string.h>

#include "check.h"
#include "../devlist.h"

static int changed_answers;	/* GETCONF answers "changed" this many times */
static int calls;

int
ioctl(int fd, unsigned long req, ...)
{
	va_list ap;
	void *arg;
	struct pci_conf_io *pc;

	(void)fd;
	va_start(ap, req);
	arg = va_arg(ap, void *);
	va_end(ap);
	if (req != PCIOCGETCONF) {
		errno = ENOTTY;
		return (-1);
	}
	pc = arg;
	calls++;
	if (changed_answers > 0) {
		changed_answers--;
		pc->status = PCI_GETCONF_LIST_CHANGED;
		pc->num_matches = 0;
		return (0);
	}
	memset(pc->matches, 0, 2 * sizeof(struct pci_conf));
	pc->matches[0].pc_sel = (struct pcisel){ .pc_bus = 1 };
	pc->matches[1].pc_sel = (struct pcisel){ .pc_bus = 2 };
	pc->num_matches = 2;
	pc->status = PCI_GETCONF_LAST_DEVICE;
	return (0);
}

int
main(void)
{
	struct devlist dl;

	/* No change: both devices, one call. */
	calls = 0;
	changed_answers = 0;
	CHECK(devlist_read(0, &dl) == 0);
	CHECK(dl.n == 2 && dl.dev[1].sel.pc_bus == 2 && calls == 1);
	devlist_free(&dl);

	/* Changed twice, then well: the list is read again and is whole. */
	calls = 0;
	changed_answers = 2;
	CHECK(devlist_read(0, &dl) == 0);
	CHECK(dl.n == 2 && calls == 3);
	devlist_free(&dl);

	/* Changed every time: an error, and no short list. */
	calls = 0;
	changed_answers = 100;
	CHECK(devlist_read(0, &dl) == EAGAIN);
	CHECK(dl.n == 0 && dl.dev == NULL && calls == 3);
	return (CHECK_DONE());
}
