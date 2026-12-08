# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/arm64

ATF_TESTS_C=	align_fixup_decode_test \
		align_fixup_emulate_test \
		align_fixup_refuse_test \
		ampere_altra_test \
		pcie_device_mappings_io_test \
		pcie_device_mappings_test \
		pcie_device_mappings_weird_test \
		weird_decoder_test \
		weird_fixup_glue_test \
		weird_target_test

CFLAGS+=	-I${SRCTOP}/sys/arm64/arm64 \
		-idirafter ${SRCTOP}/sys

# The identity of the Altra is held to the row of the host bridge table that
# spells it: the row is taken out of the source by name.
ampere_altra_test.o ampere_altra_test.pieo: row_extract.inc
row_extract.inc: ${.CURDIR}/extract_row.sh \
    ${SRCTOP}/sys/dev/pci/pci_host_generic_acpi.c
	sh ${.CURDIR}/extract_row.sh ${SRCTOP} > ${.TARGET}
CFLAGS.ampere_altra_test.c+=	-I${.OBJDIR}

# The bulk copies and fills are tested as the kernel has them: their code is
# taken out of <linux/io.h>, whole, by name.
pcie_device_mappings_io_test.o pcie_device_mappings_io_test.pieo: io_extract.inc
io_extract.inc: ${.CURDIR}/extract_io.sh \
    ${SRCTOP}/sys/compat/linuxkpi/common/include/linux/io.h
	sh ${.CURDIR}/extract_io.sh ${SRCTOP} > ${.TARGET}
# The code taken from the kernel is built with the warnings of the kernel.
CFLAGS.pcie_device_mappings_io_test.c+=	-I${.OBJDIR} -Wno-cast-align
CLEANFILES+=	row_extract.inc io_extract.inc

.include <bsd.test.mk>
