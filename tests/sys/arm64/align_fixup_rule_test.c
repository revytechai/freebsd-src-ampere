/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The rule of the Device mappings and the alignment fault emulator agree: on
 * a claimed arm64 machine a writable write-combining window gets the
 * attribute that the emulator accepts, so that memset() and memcpy() into it
 * do not panic.  A mapping that cannot write gets the read attribute, which
 * is Normal memory and faults on nothing.
 */

#include <sys/param.h>
#include <sys/types.h>

#include <stdint.h>

#include <atf-c.h>

/* The kernel's type of an attribute, which userland does not have. */
typedef	char	vm_memattr_t;
#define	_KERNEL
#include <arm64/include/vm.h>
#undef	_KERNEL
#include <arm64/arm64/pcie_machdep_attrs.h>

#include "align_fixup_emul.h"
#include "align_fixup_model.h"

/* LDR X0, [X1, #8] and STR X0, [X1, #8]. */
#define	INSN_LDR_X0_X1_8	0xf9400420
#define	INSN_STR_X0_X1_8	0xf9000420
#define	UNALIGNED_START		1
#define	ACCESS_OFFSET		8
#define	ZVA_BYTES		64
/* The bits of an entry that the test does not look at: output address, AF. */
#define	OTHER_BITS		0x0060000012345400ULL

/* The entry that maps the window: its attribute index only. */
static uint64_t rule_pte;

static int
rule_is_bulk(uint64_t addr __unused, int write, void *arg __unused)
{

	return (af_pte_is_bulk(rule_pte, write, VM_MEMATTR_DEVICE_BULK));
}

/* What the rule gives a mapping of a write-combining window, as an index. */
static int
rule_gives(enum pcie_mapping_access access)
{
	struct pcie_attrs a;

	pcie_machdep_attrs_arm64(&a);
	return (pcie_memattr_policy(&a, a.write_combining, access, false,
	    true));
}

static int
fixup_with_index(int index, uint32_t insn)
{
	struct af_fault f;
	u_int i;

	for (i = 0; i < sizeof(buf); i++)
		buf[i] = i;
	regs_init(&f.regs);
	f.regs.x[1] = (uintptr_t)buf + UNALIGNED_START;
	f.elr = 0x1000;
	f.far = (uintptr_t)buf + UNALIGNED_START + ACCESS_OFFSET;
	rule_pte = OTHER_BITS | AF_PTE_VALID |
	    ((uint64_t)index << AF_PTE_ATTRINDX_SHIFT);
	return (af_fixup_fault(&f, insn, ZVA_BYTES, rule_is_bulk, NULL, NULL));
}

/* A writable write-combining window gets the bulk attribute, not Device. */
ATF_TC_WITHOUT_HEAD(writable_window_gets_the_bulk_attribute);
ATF_TC_BODY(writable_window_gets_the_bulk_attribute, tc)
{

	ATF_CHECK_EQ(rule_gives(PCIE_ACCESS_READ_WRITE),
	    VM_MEMATTR_DEVICE_BULK);
	ATF_CHECK(rule_gives(PCIE_ACCESS_READ_WRITE) != VM_MEMATTR_DEVICE);
}

/* What the rule gives it is what the emulator accepts: store and load. */
ATF_TC_WITHOUT_HEAD(writable_window_unaligned_store_and_load_are_emulated);
ATF_TC_BODY(writable_window_unaligned_store_and_load_are_emulated, tc)
{
	int index = rule_gives(PCIE_ACCESS_READ_WRITE);

	ATF_CHECK_EQ(fixup_with_index(index, INSN_STR_X0_X1_8), 1);
	ATF_CHECK_EQ(fixup_with_index(index, INSN_LDR_X0_X1_8), 1);
}

/* The plain Device attribute would have panicked: the emulator refuses it. */
ATF_TC_WITHOUT_HEAD(plain_device_would_not_be_emulated);
ATF_TC_BODY(plain_device_would_not_be_emulated, tc)
{

	ATF_CHECK_EQ(fixup_with_index(VM_MEMATTR_DEVICE, INSN_STR_X0_X1_8), 0);
	ATF_CHECK_EQ(fixup_with_index(VM_MEMATTR_DEVICE, INSN_LDR_X0_X1_8), 0);
}

/* A mapping that cannot write gets the read attribute, not the bulk one. */
ATF_TC_WITHOUT_HEAD(read_only_window_does_not_get_the_bulk_attribute);
ATF_TC_BODY(read_only_window_does_not_get_the_bulk_attribute, tc)
{

	ATF_CHECK_EQ(rule_gives(PCIE_ACCESS_READ_ONLY), PCIE_ARM64_WINDOW_READ);
	ATF_CHECK(rule_gives(PCIE_ACCESS_READ_ONLY) != VM_MEMATTR_DEVICE_BULK);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, writable_window_gets_the_bulk_attribute);
	ATF_TP_ADD_TC(tp, writable_window_unaligned_store_and_load_are_emulated);
	ATF_TP_ADD_TC(tp, plain_device_would_not_be_emulated);
	ATF_TP_ADD_TC(tp, read_only_window_does_not_get_the_bulk_attribute);
	return (atf_no_error());
}
