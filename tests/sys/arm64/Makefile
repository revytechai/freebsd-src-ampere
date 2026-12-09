# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/arm64

TESTS_SUBDIRS+=	ampere

ATF_TESTS_C=	align_fixup_decode_test \
		align_fixup_emulate_test \
		align_fixup_pte_test \
		align_fixup_refuse_test \
		align_fixup_why_test \
		pcie_device_mappings_decide_test \
		pcie_device_mappings_enable_test \
		pcie_device_mappings_io_test \
		pcie_device_mappings_kept_race_test \
		pcie_device_mappings_kept_test \
		pcie_device_mappings_platform_test \
		pcie_device_mappings_test \
		pcie_device_mappings_weird_test \
		pcie_mcfg_detect_test \
		pcie_platform_test \
		weird_decoder_test \
		weird_fixup_glue_test \
		weird_target_test

CFLAGS+=	-I${SRCTOP}/sys/arm64/arm64 \
		-idirafter ${SRCTOP}/sys

# The ranges that a driver keeps are read while another thread changes them.
LIBADD.pcie_device_mappings_kept_race_test+=	pthread

# The words of the console are held to the manual page that lists them: the
# list and the example are taken out of the page, by name.
align_fixup_why_test.o align_fixup_why_test.pieo: man_extract.inc
man_extract.inc: ${.CURDIR}/extract_man.sh \
    ${SRCTOP}/share/man/man4/man4.aarch64/pcie_device_mappings.4
	sh ${.CURDIR}/extract_man.sh ${SRCTOP} > ${.TARGET}
CFLAGS.align_fixup_why_test.c+=	-I${.OBJDIR}
CLEANFILES+=	man_extract.inc
# The bulk copies and fills are tested as the kernel has them: their code is
# taken out of linux_io.c, whole, by name.
pcie_device_mappings_io_test.o pcie_device_mappings_io_test.pieo: io_extract.inc
io_extract.inc: ${.CURDIR}/extract_io.sh \
    ${SRCTOP}/sys/compat/linuxkpi/common/src/linux_io.c
	sh ${.CURDIR}/extract_io.sh ${SRCTOP} > ${.TARGET}
# The code taken from the kernel is built with the warnings of the kernel.
CFLAGS.pcie_device_mappings_io_test.c+=	-I${.OBJDIR} -Wno-cast-align
CLEANFILES+=	io_extract.inc

.include <bsd.test.mk>
