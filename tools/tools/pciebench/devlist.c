/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/pciio.h>

#include <dev/pci/pcireg.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "devlist.h"
#include "shared/selector.h"

/* The devices that one PCIOCGETCONF call returns. */
#define	CONF_BATCH	64
void
sel_format(const struct pcisel *sel, char *buf, size_t len)
{

	snprintf(buf, len, "%u:%u:%u:%u", (unsigned)sel->pc_domain,
	    (unsigned)sel->pc_bus, (unsigned)sel->pc_dev,
	    (unsigned)sel->pc_func);
}

bool
sel_parse(const char *s, struct pcisel *sel)
{
	uint32_t domain;
	uint8_t bus, slot, func;

	/* The tool prints a selector as pci<domain:bus:slot:function>. */
	if (s != NULL && strncmp(s, SEL_PREFIX, strlen(SEL_PREFIX)) == 0)
		s += strlen(SEL_PREFIX);
	if (!sel_fields_parse(s, &domain, &bus, &slot, &func))
		return (false);
	sel->pc_domain = domain;
	sel->pc_bus = bus;
	sel->pc_dev = slot;
	sel->pc_func = func;
	return (true);
}

bool
sel_equal(const struct pcisel *a, const struct pcisel *b)
{

	return (a->pc_domain == b->pc_domain && a->pc_bus == b->pc_bus &&
	    a->pc_dev == b->pc_dev && a->pc_func == b->pc_func);
}

void
devlist_free(struct devlist *dl)
{

	free(dl->dev);
	*dl = (struct devlist){ .dev = NULL };
}

/* The memory BARs of one device: what the BAR registers and the kernel say. */
static void
read_bars(int fd, struct devinfo *d)
{
	struct pci_bar_io bio;
	struct bar *b;
	uint32_t v;

	for (int i = 0; i < BARS_MAX && d->nbar < BARS_MAX; i++) {
		int reg = PCIR_BAR(i);
		bool is64;

		if (!pci_cfg_read(fd, &d->sel, reg, sizeof(uint32_t), &v) ||
		    (v & PCIM_BAR_IO_SPACE) != 0)
			continue;
		/* The upper half of a 64-bit BAR is not a BAR of its own. */
		is64 = (v & PCIM_BAR_MEM_TYPE) == PCIM_BAR_MEM_64;
		if (is64)
			i++;
		memset(&bio, 0, sizeof(bio));
		bio.pbi_sel = d->sel;
		bio.pbi_reg = reg;
		if (ioctl(fd, PCIOCGETBAR, &bio) != 0 || bio.pbi_length == 0)
			continue;
		b = &d->bar[d->nbar++];
		b->reg = reg;
		b->is64 = is64;
		b->prefetchable = (v & PCIM_BAR_MEM_PREFETCH) != 0;
		b->enabled = bio.pbi_enabled != 0;
		b->length = bio.pbi_length;
	}
}

/* How many times the list is read again when the devices changed under it. */
#define	LIST_ATTEMPTS	3

static int
devlist_read_once(int fd, struct devlist *dl, bool *changed)
{
	struct pci_conf conf[CONF_BATCH];
	struct pci_conf_io pc;
	size_t cap = 0;

	*dl = (struct devlist){ .dev = NULL };
	*changed = false;
	memset(&pc, 0, sizeof(pc));
	pc.match_buf_len = sizeof(conf);
	pc.matches = conf;
	do {
		if (ioctl(fd, PCIOCGETCONF, &pc) != 0) {
			int e = errno;

			devlist_free(dl);
			return (e);
		}
		if (pc.status == PCI_GETCONF_ERROR) {
			devlist_free(dl);
			return (EIO);
		}
		if (pc.status == PCI_GETCONF_LIST_CHANGED) {
			*changed = true;
			devlist_free(dl);
			return (0);
		}
		for (unsigned i = 0; i < pc.num_matches; i++) {
			struct devinfo *d;

			if (dl->n == cap) {
				cap = cap == 0 ? CONF_BATCH : cap * 2;
				d = realloc(dl->dev, cap * sizeof(*d));
				if (d == NULL) {
					devlist_free(dl);
					return (ENOMEM);
				}
				dl->dev = d;
			}
			d = &dl->dev[dl->n++];
			memset(d, 0, sizeof(*d));
			d->sel = conf[i].pc_sel;
			d->vendor = conf[i].pc_vendor;
			d->device = conf[i].pc_device;
			d->class = conf[i].pc_class;
			d->subclass = conf[i].pc_subclass;
			d->hdrtype = conf[i].pc_hdr & PCIM_HDRTYPE;
			strlcpy(d->driver, conf[i].pd_name, sizeof(d->driver));
			d->display = d->class == PCIC_DISPLAY;
			if (d->display && d->hdrtype == PCIM_HDRTYPE_NORMAL)
				read_bars(fd, d);
		}
		pc.offset += pc.num_matches;
	} while (pc.status == PCI_GETCONF_MORE_DEVS);
	return (0);
}

int
devlist_read(int fd, struct devlist *dl)
{
	bool changed;
	int error;

	for (int attempt = 0; attempt < LIST_ATTEMPTS; attempt++) {
		error = devlist_read_once(fd, dl, &changed);
		if (error != 0 || !changed)
			return (error);
	}
	return (EAGAIN);
}

bool
bar_skipped(const struct bar *bar, uint64_t min_bar)
{

	return (bar->prefetchable && bar->length < min_bar);
}
