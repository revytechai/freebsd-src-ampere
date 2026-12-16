# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/pci

ATF_TESTS_C=	pci_host_generic_ecam_test \
		pci_host_generic_ecam_weird_test \
		pcie_bridge_windows_test \
		pcie_change_attr_test \
		pcie_device_mappings_decide_test \
		pcie_device_mappings_enable_test \
		pcie_device_mappings_kept_race_test \
		pcie_device_mappings_kept_test \
		pcie_device_mappings_platform_test \
		pcie_device_mappings_test \
		pcie_device_mappings_weird_test \
		pcie_ecam_knob_test \
		pcie_knob_word_test \
		pcie_mcfg_detect_test \
		pcie_mcfg_quirks_test \
		pcie_nothing_claimed_test \
		pcie_platform_test \
		pcie_window_access_test \
		pcie_window_kernel_path_test \
		pcie_window_pager_test \
		pcie_window_view_test \
		pcie_window_permission_test \
		pcie_window_protect_test

CFLAGS+=	-I${.CURDIR} \
		-idirafter ${SRCTOP}/sys

# The ranges that a driver keeps are read while another thread changes them.
LIBADD.pcie_device_mappings_kept_race_test+=	pthread

.include <bsd.test.mk>
