# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/linuxkpi

ATF_TESTS_C=	pcie_mappings_decide_test \
		pcie_mappings_test \
		pcie_mappings_weird_test

LIBADD.pcie_mappings_decide_test+=	pthread

CFLAGS+=	-I${SRCTOP}/sys/compat/linuxkpi/common/include \
		-I${SRCTOP}/tests/sys/shim

# The bulk copies and fills are tested as the kernel has them: their code is
# taken out of <linux/io.h>, whole, by name.
pcie_mappings_weird_test.o: io_extract.inc
io_extract.inc: ${.CURDIR}/extract_io.sh \
    ${SRCTOP}/sys/compat/linuxkpi/common/include/linux/io.h
	sh ${.CURDIR}/extract_io.sh ${SRCTOP} > ${.TARGET}
CFLAGS.pcie_mappings_weird_test.c+=	-I${.OBJDIR}
CLEANFILES+=	io_extract.inc

.include <bsd.test.mk>
