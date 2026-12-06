# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/platformquirks/ampere/altra

# The tests of the Ampere Altra link the files of the platform, as the
# kernel does, so that what they check is what the kernel registers.
.PATH:		${SRCTOP}/sys/arm64/ampere/altra

# identity
ALTRA_FILES=	altra_platform.c

# The files of the domains, in the order of their names.

# pcie_host
ALTRA_FILES+=	altra_pcie_host.c

ATF_TESTS_C=	altra_platform_test \
		altra_weird_test

# The tests of the domains, in the order of their names.

# pcie_host
ATF_TESTS_C+=	altra_pcie_host_test

.for t in ${ATF_TESTS_C}
SRCS.${t}=	${t}.c ${ALTRA_FILES}
.endfor

# The helpers of the tests of the framework are shared.
CFLAGS+=	-I${SRCTOP}/tests/sys/shim \
		-I${.CURDIR}/../.. \
		-idirafter ${SRCTOP}/sys

.include <bsd.test.mk>
