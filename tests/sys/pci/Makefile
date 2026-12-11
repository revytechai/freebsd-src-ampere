# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/pci

ATF_TESTS_C=	pci_host_generic_ecam_test \
		pci_host_generic_ecam_weird_test \
		pcie_window_compat_test

# The compatibility suite is the code of tools/tools/pciebench (barcompat), run
# here as a test of the kernel it runs on.
PCIEBENCH=	${SRCTOP}/tools/tools/pciebench
.PATH:		${PCIEBENCH}
.include "${PCIEBENCH}/compat.sources.mk"
SRCS.pcie_window_compat_test= pcie_window_compat_test.c ${COMPATSRCS} \
		guard.c baraccess.c barattr.c barready.c bartarget.c \
		devlist.c pcicfg.c
CFLAGS.pcie_window_compat_test+= -I${PCIEBENCH}

CFLAGS+=	-I${.CURDIR} \
		-idirafter ${SRCTOP}/sys

.include <bsd.test.mk>
