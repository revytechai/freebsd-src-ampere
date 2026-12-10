/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the table that arm64 gives the rule of the Device mappings of PCIe
 * windows (sys/arm64/arm64/pcie_machdep_attrs.h): the kernel's names of the
 * attributes, six distinct values.
 */

#include <sys/param.h>
#include <sys/types.h>

#include <stdint.h>

#include <atf-c.h>

/*
 * The kernel's names of the attributes, from the tree, not from this host:
 * the write-combining name that arm64 defines is the kernel's own.
 */
/* The kernel's type of an attribute, which userland does not have. */
typedef	char	vm_memattr_t;
#define	_KERNEL
#include <arm64/include/vm.h>
#undef	_KERNEL
#include <arm64/arm64/pcie_machdep_attrs.h>

#include "pcie_attrs_common.h"

/* arm64 has a name for each of the six attributes of the rule. */
#define	ARM64_DISTINCT	6

PCIE_ATTRS_TESTS(arm64_table_has_six_distinct_values,
    arm64_table_has_the_kernels_names, pcie_machdep_attrs_arm64,
    ARM64_DISTINCT, { .uncacheable = VM_MEMATTR_UNCACHEABLE,
    .write_combining = VM_MEMATTR_WRITE_COMBINING,
    .write_back = VM_MEMATTR_WRITE_BACK, .device = VM_MEMATTR_DEVICE,
    .device_bulk = VM_MEMATTR_DEVICE_BULK, .device_np = VM_MEMATTR_DEVICE_NP,
    .window_read = VM_MEMATTR_UNCACHEABLE })

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, arm64_table_has_six_distinct_values);
	ATF_TP_ADD_TC(tp, arm64_table_has_the_kernels_names);
	return (atf_no_error());
}
