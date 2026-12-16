# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/arm64

ATF_TESTS_C=	align_fixup_bulk_window_test \
		align_fixup_decode_test \
		align_fixup_emulate_test \
		align_fixup_pte_test \
		align_fixup_refuse_test \
		align_fixup_rule_test \
		pcie_machdep_attrs_test \
		weird_decoder_test \
		weird_fixup_glue_test \
		weird_target_test

CFLAGS+=	-I${SRCTOP}/sys/arm64/arm64 \
		-I${SRCTOP}/tests/sys/pci \
		-idirafter ${SRCTOP}/sys

.include <bsd.test.mk>
