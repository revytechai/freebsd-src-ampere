# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/arm64/ampere/altra

ATF_TESTS_C=	altra_mcfg_test

CFLAGS+=	-idirafter ${SRCTOP}/sys

# The identity of the Altra is held to the row of the host bridge table that
# spells it: the row is taken out of the source by name.
altra_mcfg_test.o altra_mcfg_test.pieo: row_extract.inc
row_extract.inc: ${.CURDIR}/extract_row.sh \
    ${SRCTOP}/sys/dev/pci/pci_host_generic_acpi.c
	sh ${.CURDIR}/extract_row.sh ${SRCTOP} > ${.TARGET}
CFLAGS.altra_mcfg_test.c+=	-I${.OBJDIR}
CLEANFILES+=	row_extract.inc

.include <bsd.test.mk>
