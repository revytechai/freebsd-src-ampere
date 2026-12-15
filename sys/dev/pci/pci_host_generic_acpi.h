/*-
 * Copyright (C) 2018 Cavium Inc.
 * Copyright (c) 2015 Ruslan Bukin <br@bsdpad.com>
 * Copyright (c) 2014 The FreeBSD Foundation
 * All rights reserved.
 *
 * This software was developed by Semihalf under
 * the sponsorship of the FreeBSD Foundation.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 * notice, this list of conditions and the following disclaimer in the
 * documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

#ifndef	_DEV_PCI_PCI_HOST_GENERIC_ACPI_H_
#define	_DEV_PCI_PCI_HOST_GENERIC_ACPI_H_

#include <dev/pci/pcie_platform.h>

struct generic_pcie_acpi_softc {
	struct generic_pcie_core_softc base;
	/* What the platforms say of this bridge, kept until it is attached. */
	struct pcie_bridge_id	bridge_id;
	struct pcie_bridge_resolved bridge_resolved;
	bool			bridge_known;
	/* The identity of its table, copied: the id points into these. */
	char			bridge_oem_id[PCIE_OEM_ID_SIZE];
	char			bridge_oem_table_id[PCIE_OEM_TABLE_ID_SIZE];
	int segment;
	uint32_t		osc_ctl;
	ACPI_BUFFER		ap_prt;		/* interrupt routing table */
};

DECLARE_CLASS(generic_pcie_acpi_driver);

int pci_host_generic_acpi_init(device_t dev);
/* Undo the keeping of windows of pci_host_generic_acpi_init(), if the attach fails after it. */
void pci_host_generic_acpi_undo(device_t dev);

#endif /* !_DEV_PCI_PCI_HOST_GENERIC_ACPI_H_ */
