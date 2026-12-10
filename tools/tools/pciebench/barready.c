/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Is a read of a BAR safe: the device answers, decodes memory and is in D0.
 * Only configuration reads; any doubt is a no.
 */

#include <sys/types.h>

#include <dev/pci/pcireg.h>

#include <sys/param.h>

#include <stdio.h>

#include "pciebench.h"

/* The depth of the capability walk, so that a loop in the list ends. */
#define	CAP_WALK_MAX		48
#define	CAP_PTR_MASK		0xfc

/* A configuration read of a device that is gone or powered off is all ones. */
#define	CFG_ALL_ONES_16		0xffff

/*
 * The power state of the device: true when the Power Management capability
 * says D0, or when the device has none (it is then always on); false when it
 * says anything else, or when the capability list cannot be read.
 */
static bool
power_is_d0(int fd, const struct pcisel *sel, char *why, size_t len)
{
	uint32_t status, ptr, id, next, pmcs;

	if (!pci_cfg_read(fd, sel, PCIR_STATUS, sizeof(uint16_t), &status)) {
		snprintf(why, len, "the status register cannot be read");
		return (false);
	}
	if ((status & PCIM_STATUS_CAPPRESENT) == 0)
		return (true);
	if (!pci_cfg_read(fd, sel, PCIR_CAP_PTR, sizeof(uint8_t), &ptr)) {
		snprintf(why, len, "the power state is not known");
		return (false);
	}
	for (int hop = 0; hop < CAP_WALK_MAX; hop++) {
		ptr &= CAP_PTR_MASK;
		if (ptr == 0)
			return (true);
		if (!pci_cfg_read(fd, sel, (int)ptr + PCICAP_ID,
		    sizeof(uint8_t), &id) || !pci_cfg_read(fd, sel,
		    (int)ptr + PCICAP_NEXTPTR, sizeof(uint8_t), &next)) {
			snprintf(why, len, "the power state is not known");
			return (false);
		}
		if (id != PCIY_PMG) {
			ptr = next;
			continue;
		}
		if (!pci_cfg_read(fd, sel, (int)ptr + PCIR_POWER_STATUS,
		    sizeof(uint16_t), &pmcs)) {
			snprintf(why, len, "the power state is not known");
			return (false);
		}
		if ((pmcs & PCIM_PSTAT_DMASK) != PCIM_PSTAT_D0) {
			snprintf(why, len, "the device is not in power state D0");
			return (false);
		}
		return (true);
	}
	snprintf(why, len, "the capability list does not end");
	return (false);
}

/*
 * Is a read of the BAR safe: the device answers (a read of all ones is a
 * device that is gone or off), memory decoding is on, and it is in D0 (a
 * device in a lower power state may not answer, and a read that is not
 * answered is an error on the bus).  Only configuration reads; any doubt is
 * a no.
 */
bool
bar_readable(int fd, const struct pcisel *sel, char *why, size_t len)
{
	uint32_t vendor, cmd;

	if (!pci_cfg_read(fd, sel, PCIR_VENDOR, sizeof(uint16_t), &vendor) ||
	    vendor == CFG_ALL_ONES_16) {
		snprintf(why, len, "the device does not answer");
		return (false);
	}
	if (!pci_cfg_read(fd, sel, PCIR_COMMAND, sizeof(uint16_t), &cmd) ||
	    cmd == CFG_ALL_ONES_16) {
		snprintf(why, len, "the command register cannot be read");
		return (false);
	}
	if ((cmd & PCIM_CMD_MEMEN) == 0) {
		snprintf(why, len, "memory decoding is off");
		return (false);
	}
	return (power_is_d0(fd, sel, why, len));
}
