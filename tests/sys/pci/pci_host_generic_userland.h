/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The driver's own flag list, read from its header: the kernel types that
 * header names are declared here, and pci_if.h of this directory stands in
 * for the one the kernel build generates.  No test spells a flag value.
 */

#ifndef	_PCI_HOST_GENERIC_USERLAND_H_
#define	_PCI_HOST_GENERIC_USERLAND_H_

#include <sys/types.h>

struct resource;
struct kobj_class;
struct rman {
	int	unused;
};
typedef struct _device *device_t;
typedef uintptr_t bus_space_handle_t;
typedef struct bus_dma_tag *bus_dma_tag_t;
#define	DECLARE_CLASS(name)	extern struct kobj_class name

#include <dev/pci/pci_host_generic.h>

#endif	/* _PCI_HOST_GENERIC_USERLAND_H_ */
