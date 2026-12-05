# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/platformquirks

ATF_TESTS_C=	decision_test \
		matcher_test

LIBADD.decision_test+=	pthread

CFLAGS+=	-I${SRCTOP}/tests/sys/shim

.include <bsd.test.mk>
