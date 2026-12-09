# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/arm64

ATF_TESTS_C=	pcie_platform_test

CFLAGS+=	-I${SRCTOP}/sys/arm64/arm64 \
		-idirafter ${SRCTOP}/sys

.include <bsd.test.mk>
