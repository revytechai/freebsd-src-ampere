/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The stand-ins that the tests of the policy of the Device mappings share:
 * distinct values for the attributes that it tells apart, the table that
 * names them with the read attribute of arm64's kind, and the RAM of a
 * made-up machine.
 */

#ifndef	_TESTS_SYS_PCI_PCIE_POLICY_COMMON_H_
#define	_TESTS_SYS_PCI_PCIE_POLICY_COMMON_H_

#include <sys/param.h>

#include <stdint.h>

#include <dev/pci/pcie_device_mappings.h>

/* Distinct stand-ins for the attributes that the policy tells apart. */
#define	UC	1
#define	WC	2
#define	WB	3
#define	DEV	4
#define	BULK	5
#define	NP	6
#define	OTHER	7

static const struct pcie_attrs attrs = {
	.uncacheable = UC,
	.write_combining = WC,
	.write_back = WB,
	.device = DEV,
	.device_bulk = BULK,
	.device_np = NP,
	.window_read = UC,
};

/* The page of a mapping; the sizes and the addresses are the tests' own. */
#define	PAGE		0x1000UL
/* RAM of the tests: two ranges, with a hole that is not RAM between them. */
static const uint64_t ram[] = {
	0x40000000UL, 0x80000000UL,
	UINT64_C(0x200000000), UINT64_C(0x240000000)
};
#define	NRAM		nitems(ram)
#define	HOLE_PA		UINT64_C(0x100000000)	/* between the two ranges of RAM */
#define	RAM_PA		0x50000000UL	/* in the first range */
#define	HIGH_RAM_PA	UINT64_C(0x210000000)	/* in the second range */

/* The policy of the tests' table for the range of a page at "pa". */
static __inline int
policy_access(uint64_t pa, int attr, enum pcie_mapping_access access,
    bool window_page)
{

	return (pcie_memattr_policy(&attrs, attr, access,
	    pcie_in_ram(pa, PAGE, ram, NRAM), window_page));
}

#endif	/* _TESTS_SYS_PCI_PCIE_POLICY_COMMON_H_ */
