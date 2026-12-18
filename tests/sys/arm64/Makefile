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
		pcie_bar_test \
		pcie_machdep_attrs_test \
		weird_decoder_test \
		weird_fixup_glue_test \
		weird_target_test

CFLAGS+=	-I${SRCTOP}/sys/arm64/arm64 \
		-I${SRCTOP}/tests/sys/pci \
		-idirafter ${SRCTOP}/sys

pcie_bar_test.o pcie_bar_test.pieo: bar_path.inc
bar_path.inc: ${.CURDIR}/extract_bar.sh ${SRCTOP}/sys/dev/pci/pci_user.c \
    ${SRCTOP}/sys/dev/pci/pcie_device_mappings.c ${SRCTOP}/sys/vm/sg_pager.c \
    ${SRCTOP}/sys/vm/vm_page.c ${SRCTOP}/sys/vm/vm_page.h \
    ${SRCTOP}/sys/arm64/arm64/pmap.c
	sh ${.CURDIR}/extract_bar.sh ${SRCTOP} > ${.TARGET}
CFLAGS.pcie_bar_test.c+=	-I${.OBJDIR}
CLEANFILES+=	bar_path.inc

.include <bsd.test.mk>
