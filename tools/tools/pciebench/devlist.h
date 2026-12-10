/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The devices of the machine as the kernel lists them (PCIOCGETCONF), and the
 * memory BARs of the display devices among them.  Every address is read from
 * the live list; none is written down in the tool.
 */

#ifndef _PCIEBENCH_DEVLIST_H_
#define	_PCIEBENCH_DEVLIST_H_

#include <sys/types.h>
#include <sys/pciio.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The device node of the PCI bus. */
#define	PCI_DEVICE_NODE		"/dev/pci"
/* The word that the tool puts before a selector in its tables and ids. */
#define	SEL_PREFIX		"pci"

/* The room for a selector as text: four decimal fields and the colons. */
#define	SEL_TEXT_MAX		32

/* A header of type 0 has six BARs: the most a device has. */
#define	BARS_MAX		6

struct bar {
	int		reg;		/* the configuration register of the BAR */
	bool		prefetchable;
	bool		is64;
	bool		enabled;	/* memory decoding is on */
	uint64_t	length;
};

struct devinfo {
	struct pcisel	sel;
	uint16_t	vendor;
	uint16_t	device;
	uint8_t		class;
	uint8_t		subclass;
	uint8_t		hdrtype;
	char		driver[PCI_MAXNAMELEN + 1];	/* "none" when unclaimed */
	bool		display;
	struct bar	bar[BARS_MAX];
	size_t		nbar;		/* the memory BARs found; display devices only */
};

struct devlist {
	struct devinfo	*dev;
	size_t		n;
};

/* One configuration read; false if the kernel refused it. */
bool	pci_cfg_read(int fd, const struct pcisel *sel, int reg, int width,
	    uint32_t *out);
/* Is this BAR left alone: a prefetchable one smaller than min_bar bytes? */
bool	bar_skipped(const struct bar *bar, uint64_t min_bar);
/* Read the list from the open device node; returns 0 or an errno. */
int	devlist_read(int fd, struct devlist *dl);
void	devlist_free(struct devlist *dl);
/* "domain:bus:slot:func" in decimal, as the tool names a device. */
void	sel_format(const struct pcisel *sel, char *buf, size_t len);
/* Parse the same form; true on success. */
bool	sel_parse(const char *s, struct pcisel *sel);
bool	sel_equal(const struct pcisel *a, const struct pcisel *b);

#endif	/* _PCIEBENCH_DEVLIST_H_ */
