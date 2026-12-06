# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/linuxkpi

# The tests link the made-up platform of the tests of the framework, with
# its row of the memory domain, registered as a real platform is.
.PATH:		${SRCTOP}/tests/sys/platformquirks/fixtures
FIXTURES=	fixture_platform.c fixture_quirks.c fixture_memory.c

ATF_TESTS_C=	pcie_mappings_decide_test \
		pcie_mappings_test \
		pcie_mappings_weird_io_test \
		pcie_mappings_weird_windows_test \
		pcie_mappings_windows_test

.for t in ${ATF_TESTS_C}
SRCS.${t}=	${t}.c ${FIXTURES}
.endfor

LIBADD.pcie_mappings_decide_test+=	pthread
LIBADD.pcie_mappings_windows_test+=	pthread

CFLAGS+=	-I${SRCTOP}/sys/compat/linuxkpi/common/include \
		-I${SRCTOP}/tests/sys/shim \
		-I${SRCTOP}/tests/sys/platformquirks \
		-idirafter ${SRCTOP}/sys

# The bulk copies and fills are tested as the kernel has them: their code is
# taken out of <linux/io.h>, whole, by name.
pcie_mappings_weird_io_test.o pcie_mappings_weird_io_test.pieo: io_extract.inc
io_extract.inc: ${.CURDIR}/extract_io.sh \
    ${SRCTOP}/sys/compat/linuxkpi/common/include/linux/io.h
	sh ${.CURDIR}/extract_io.sh ${SRCTOP} > ${.TARGET}
# The code taken from the kernel is built with the warnings of the kernel.
CFLAGS.pcie_mappings_weird_io_test.c+=	-I${.OBJDIR} -Wno-cast-align
CLEANFILES+=	io_extract.inc

.include <bsd.test.mk>
