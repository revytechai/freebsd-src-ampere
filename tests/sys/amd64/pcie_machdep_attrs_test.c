/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the table that amd64 gives the rule of the Device mappings of PCIe
 * windows (sys/amd64/amd64/pcie_machdep_attrs.h): the kernel's names of the
 * attributes, four distinct values, the three device attributes being the one
 * uncacheable attribute.
 */

#include <sys/param.h>
#include <sys/types.h>

#include <stdint.h>

#include <atf-c.h>

/* The kernel's type of an attribute, which userland does not have. */
typedef	char	vm_memattr_t;

/* The kernel's names of the attributes, from the tree, not from this host. */
#include <amd64/include/vm.h>
#include <amd64/amd64/pcie_machdep_attrs.h>

#include "pcie_attrs_common.h"

/* x86 has three attributes: UC, WC and WB; UC stands for the device three. */
#define	AMD64_DISTINCT	3

/* No second index for the bulk case: nothing is emulated. */
PCIE_ATTRS_TESTS(amd64_table_has_three_distinct_values,
    amd64_table_has_the_kernels_names, pcie_machdep_attrs_amd64,
    AMD64_DISTINCT, { .uncacheable = VM_MEMATTR_UNCACHEABLE,
    .write_combining = VM_MEMATTR_WRITE_COMBINING,
    .write_back = VM_MEMATTR_WRITE_BACK,
    .device = VM_MEMATTR_UNCACHEABLE, .device_bulk = VM_MEMATTR_UNCACHEABLE,
    .device_np = VM_MEMATTR_UNCACHEABLE,
    .window_read = VM_MEMATTR_UNCACHEABLE })

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, amd64_table_has_three_distinct_values);
	ATF_TP_ADD_TC(tp, amd64_table_has_the_kernels_names);
	return (atf_no_error());
}
