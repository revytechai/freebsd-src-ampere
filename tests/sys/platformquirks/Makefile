# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 REVYTECH, Inc.
# Copyright (c) 2026 Mark LaPointe

TESTSDIR=	${TESTSBASE}/sys/platformquirks

# The tests of the framework link a made-up platform, registered as a real
# one is.  The tests of a real platform are in the directory of the vendor
# and the platform.
.PATH:		${.CURDIR}/fixtures
FIXTURES=	fixture_platform.c fixture_quirks.c

ATF_TESTS_C=	boot_message_test \
		decision_test \
		knob_word_test \
		lookup_test \
		matcher_test \
		memory_knob_test \
		memory_rules_test \
		memory_weird_test \
		registration_test \
		value_test \
		weird_acpi_matcher_test \
		weird_decision_test \
		weird_fdt_smbios_matcher_test \
		weird_flags_format_test \
		weird_racing_test \
		weird_registry_test \
		weird_value_messages_test \
		weird_value_words_test

.for t in ${ATF_TESTS_C}
SRCS.${t}=	${t}.c ${FIXTURES}
.endfor

LIBADD.decision_test+=		pthread
LIBADD.weird_decision_test+=	pthread
LIBADD.weird_racing_test+=	pthread

TESTS_SUBDIRS+=	ampere

# The shim stands in for <sys/platform_quirks.h>; the framework headers it
# includes are found in the kernel source tree, after the system headers.
CFLAGS+=	-I${SRCTOP}/tests/sys/shim \
		-idirafter ${SRCTOP}/sys

# The handlers and the lookup are tested as the kernel has them: their code
# is taken out of the kernel sources, whole, by name.
knob_word_test.o knob_word_test.pieo: knob_extract.inc
knob_extract.inc: ${.CURDIR}/extract_kernel.sh \
    ${SRCTOP}/sys/dev/platform_quirks/pq_knob.c
	sh ${.CURDIR}/extract_kernel.sh \
	    ${SRCTOP}/sys/dev/platform_quirks/pq_knob.c \
	    fn:platform_string_sysctl fn:platform_knob_word > ${.TARGET}
CFLAGS.knob_word_test.c+=	-I${.OBJDIR}
CLEANFILES+=	knob_extract.inc

lookup_test.o lookup_test.pieo: lookup_extract.inc
lookup_extract.inc: ${.CURDIR}/extract_kernel.sh \
    ${SRCTOP}/sys/dev/platform_quirks/pq_identity_acpi.c \
    ${SRCTOP}/sys/dev/platform_quirks/pq_identity_fdt.c \
    ${SRCTOP}/sys/dev/platform_quirks/pq_registry.c
	{ sh ${.CURDIR}/extract_kernel.sh \
	    ${SRCTOP}/sys/dev/platform_quirks/pq_identity_acpi.c \
	    def:PQ_ACPI_TABLE_FIRST_INSTANCE fn:platform_identity_acpi; \
	  sh ${.CURDIR}/extract_kernel.sh \
	    ${SRCTOP}/sys/dev/platform_quirks/pq_identity_fdt.c \
	    fn:platform_identity_fdt; \
	  sh ${.CURDIR}/extract_kernel.sh \
	    ${SRCTOP}/sys/dev/platform_quirks/pq_registry.c \
	    fn:platform_op_bus_is_acpi fn:platform_op_lookup; } > ${.TARGET}
CFLAGS.lookup_test.c+=	-I${.OBJDIR}
CLEANFILES+=	lookup_extract.inc

# The handlers of the knobs of the memory domain are tested as the kernel has
# them: their code is taken out of the kernel sources, whole, by name.
memory_knob_test.o memory_knob_test.pieo: memory_extract.inc
memory_extract.inc: ${.CURDIR}/extract_kernel.sh \
    ${SRCTOP}/sys/dev/platform_quirks/pq_knob.c \
    ${SRCTOP}/sys/dev/platform_quirks/domain_memory.c \
    ${SRCTOP}/sys/arm64/arm64/align_fixup_sysctl.c
	{ sh ${.CURDIR}/extract_kernel.sh \
	    ${SRCTOP}/sys/dev/platform_quirks/pq_knob.c \
	    fn:platform_string_sysctl fn:platform_knob_word; \
	  sh ${.CURDIR}/extract_kernel.sh \
	    ${SRCTOP}/sys/dev/platform_quirks/domain_memory.c \
	    'blk:^const struct platform_value platform_pcie_mappings_values' \
	    'blk:^static int platform_pcie_mappings_setting' \
	    fn:platform_pcie_mappings_active_from_decided_flags \
	    fn:platform_pcie_mappings_check \
	    'blk:^static struct platform_knob platform_pcie_mappings_knob' \
	    fn:platform_pcie_mappings_sysctl \
	    fn:platform_pcie_mappings_values_sysctl \
	    fn:platform_pcie_mappings_active_sysctl; \
	  sh ${.CURDIR}/extract_kernel.sh \
	    ${SRCTOP}/sys/arm64/arm64/align_fixup_sysctl.c \
	    'blk:^const struct platform_value platform_align_fixup_values' \
	    'blk:^static int arm64_align_fixup_setting' \
	    fn:arm64_align_fixup_active fn:arm64_align_fixup_required \
	    fn:arm64_align_fixup_required_reason \
	    fn:arm64_align_fixup_setting_name \
	    'blk:^static struct platform_knob platform_align_fixup_knob' \
	    fn:arm64_align_fixup_write fn:arm64_align_fixup_sysctl \
	    fn:arm64_align_fixup_values_sysctl \
	    fn:arm64_align_fixup_active_sysctl \
	    fn:arm64_align_fixup_check; } > ${.TARGET}
CFLAGS.memory_knob_test.c+=	-I${.OBJDIR}
CLEANFILES+=	memory_extract.inc

.include <bsd.test.mk>
