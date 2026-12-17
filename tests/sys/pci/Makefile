# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/pci

ATF_TESTS_C=	pci_host_generic_ecam_test \
		pci_host_generic_ecam_weird_test \
		pcie_mcfg_detect_test \
		pcie_mcfg_quirks_test \
		pcie_platform_ampere_altra_test \
		pcie_platform_test

CFLAGS+=	-I${.CURDIR} \
		-idirafter ${SRCTOP}/sys

.include <bsd.test.mk>
