# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/platformquirks

ATF_TESTS_C=	decision_test \
		lookup_test \
		matcher_test \
		sysctl_test \
		value_test \
		weird_decision_test \
		weird_format_test \
		weird_matcher_test

LIBADD.decision_test+=	pthread
LIBADD.weird_decision_test+=	pthread

CFLAGS+=	-I${SRCTOP}/tests/sys/shim

# The sysctl handlers are tested as the kernel has them: their code is taken
# out of the kernel sources, whole, by name.
sysctl_test.o: sysctl_extract.inc
sysctl_extract.inc: ${.CURDIR}/extract_kernel.sh \
    ${SRCTOP}/sys/arm64/arm64/platform_quirks.c \
    ${SRCTOP}/sys/arm64/arm64/align_fixup.c \
    ${SRCTOP}/sys/sys/platform_quirks.h
	sh ${.CURDIR}/extract_kernel.sh ${SRCTOP} > ${.TARGET}
lookup_test.o: lookup_extract.inc
lookup_extract.inc: ${.CURDIR}/extract_kernel.sh \
    ${SRCTOP}/sys/arm64/arm64/platform_quirks.c
	sh ${.CURDIR}/extract_kernel.sh ${SRCTOP} lookup > ${.TARGET}
CFLAGS.lookup_test.c+=	-I${.OBJDIR}
CLEANFILES+=	lookup_extract.inc
CFLAGS.sysctl_test.c+=	-I${.OBJDIR}
CLEANFILES+=	sysctl_extract.inc

.include <bsd.test.mk>
