# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/alignfixup

ATF_TESTS_C=	align_fixup_test \
		align_fixup_weird_test

CFLAGS+=	-I${SRCTOP}/sys/arm64/arm64 \
		-I${SRCTOP}/tests/sys/shim

.include <bsd.test.mk>
