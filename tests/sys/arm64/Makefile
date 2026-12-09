# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/arm64

TESTS_SUBDIRS+=	ampere

ATF_TESTS_C=	align_fixup_decode_test \
		align_fixup_emulate_test \
		align_fixup_refuse_test \
		align_fixup_why_test \
		pcie_device_mappings_enable_test \
		pcie_device_mappings_io_test \
		pcie_device_mappings_platform_test \
		pcie_device_mappings_test \
		pcie_device_mappings_weird_test \
		weird_decoder_test \
		weird_fixup_glue_test \
		weird_target_test

CFLAGS+=	-I${SRCTOP}/sys/arm64/arm64 \
		-idirafter ${SRCTOP}/sys

# The bulk copies and fills are tested as the kernel has them: their code is
# taken out of <linux/io.h>, whole, by name.
pcie_device_mappings_io_test.o pcie_device_mappings_io_test.pieo: io_extract.inc
io_extract.inc: ${.CURDIR}/extract_io.sh \
    ${SRCTOP}/sys/compat/linuxkpi/common/include/linux/io.h
	sh ${.CURDIR}/extract_io.sh ${SRCTOP} > ${.TARGET}
# The code taken from the kernel is built with the warnings of the kernel.
CFLAGS.pcie_device_mappings_io_test.c+=	-I${.OBJDIR} -Wno-cast-align
CLEANFILES+=	io_extract.inc

.include <bsd.test.mk>
