# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/alignfixup

ATF_TESTS_C=	align_fixup_decode_test \
		align_fixup_emulate_test \
		align_fixup_refuse_test \
		align_fixup_rules_test \
		weird_decoder_test \
		weird_fixup_glue_test \
		weird_target_test

CFLAGS+=	-I${SRCTOP}/sys/arm64/arm64 \
		-I${SRCTOP}/tests/sys/shim \
		-I${SRCTOP}/tests/sys/platformquirks \
		-idirafter ${SRCTOP}/sys

.include <bsd.test.mk>
