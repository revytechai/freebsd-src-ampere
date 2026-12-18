# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/pci

ATF_TESTS_C=	pci_host_generic_ecam_test \
		pci_host_generic_ecam_weird_test \
		pcie_mcfg_detect_test \
		pcie_mcfg_quirks_test \
		pcie_platform_test

.PATH: ${.CURDIR}/fixtures
PLATFORM_TESTS!=	find ${.CURDIR} -mindepth 3 -maxdepth 3 -name '*_test.c'
.for test in ${PLATFORM_TESTS}
ATF_TESTS_C+=	${test:T:R}
.PATH: ${test:H}
.endfor

CFLAGS+=	-I${.CURDIR} \
		-idirafter ${SRCTOP}/sys

ATF_TESTS_C+=	acpi_lookup_test

.include <bsd.test.mk>
