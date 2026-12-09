# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/arm64/ampere/altra

ATF_TESTS_C=	altra_mcfg_test

CFLAGS+=	-I${SRCTOP}/sys/arm64/ampere/altra \
		-I${SRCTOP}/tests/sys/arm64 \
		-idirafter ${SRCTOP}/sys

.include <bsd.test.mk>
