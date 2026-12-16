# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/amd64

ATF_TESTS_C=	pcie_machdep_attrs_test

# The header of the table is built against the kernel's own names of the
# attributes: the vm.h of amd64, and the specialreg.h that it includes, taken
# from the tree whatever machine the test is built on.
CFLAGS+=	-I${SRCTOP}/tests/sys/pci \
		-idirafter ${SRCTOP}/sys \
		-idirafter ${.OBJDIR}/inc

# On a machine that is not amd64 the headers of the tree stand in for the
# system's: the one that names the attributes and the one that it includes.
pcie_machdep_attrs_test.o pcie_machdep_attrs_test.pieo: inc/machine
inc/machine:
	mkdir -p ${.OBJDIR}/inc
	ln -shf ${SRCTOP}/sys/amd64/include ${.OBJDIR}/inc/machine
	ln -shf ${SRCTOP}/sys/x86/include ${.OBJDIR}/inc/x86
CLEANFILES+=	inc/machine inc/x86

.include <bsd.test.mk>
