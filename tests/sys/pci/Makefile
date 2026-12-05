# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/pci

ATF_TESTS_C=	pci_host_generic_quirks_test \
		pci_host_generic_quirks_weird_test

CFLAGS+=	-I${SRCTOP}/sys/dev/pci \
		-I${SRCTOP}/tests/sys/shim

.include <bsd.test.mk>
