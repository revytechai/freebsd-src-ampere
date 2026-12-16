/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The reason the emulator is in the series: on a claimed arm64 machine a
 * writable write-combining window is a Device mapping, and memcpy() and
 * memset() into it make unaligned accesses that Device memory faults on.  A
 * window that the rule gives the bulk attribute is emulated, one that has the
 * plain Device attribute is not, and the kernel panics on it.  These tests
 * hold the rule, the page table entry and the emulator to each other.
 */

#include <sys/param.h>
#include <sys/types.h>

#include <stdint.h>
#include <string.h>

#include <atf-c.h>

/* The kernel's type of an attribute, which userland does not have. */
typedef	char	vm_memattr_t;
#define	_KERNEL
#include <arm64/include/vm.h>
#undef	_KERNEL
#include <arm64/arm64/pcie_machdep_attrs.h>

#include "align_fixup_emul.h"
#include "align_fixup_model.h"

/* LDR X0, [X1, #8] and STR X0, [X1, #8]: the 64-bit unsigned offset forms. */
#define	INSN_LDR_X0_X1_8	0xf9400420
#define	INSN_STR_X0_X1_8	0xf9000420
/* The offset of the instructions above, and a start that is not aligned. */
#define	ACCESS_OFFSET		8
#define	UNALIGNED_START		1
/* The size of the access of the instructions above, in bytes. */
#define	ACCESS_BYTES		8
/* The bits of an entry that the test does not look at: output address, AF. */
#define	OTHER_BITS		0x0060000012345400ULL
/* The size of the block that DC ZVA zeroes on the made-up machine. */
#define	ZVA_BYTES		64

/* The entry that maps the window of the test: its attribute index only. */
static uint64_t window_pte;

static uint64_t
pte_with_index(unsigned int index)
{

	return (OTHER_BITS | AF_PTE_VALID |
	    ((uint64_t)index << AF_PTE_ATTRINDX_SHIFT));
}

/* The entry that maps the addresses from window_plain_from up, if it is set. */
static uint64_t window_plain_from;
static const uint64_t window_plain_pte = OTHER_BITS | AF_PTE_VALID |
    ((uint64_t)VM_MEMATTR_DEVICE << AF_PTE_ATTRINDX_SHIFT);

/* The test of the kernel's fault handler: is this address a bulk window? */
static int
window_is_bulk(uint64_t addr, int write, void *arg __unused)
{

	if (window_plain_from != 0 && addr >= window_plain_from)
		return (af_pte_is_bulk(window_plain_pte, write,
		    VM_MEMATTR_DEVICE_BULK));
	return (af_pte_is_bulk(window_pte, write, VM_MEMATTR_DEVICE_BULK));
}

/* The window of the test, set up and mapped with the attribute asked. */
static void
window_init(struct af_fault *f, struct af_regs *r, unsigned int index,
    uint64_t insn_offset)
{
	u_int i;

	window_plain_from = 0;
	for (i = 0; i < sizeof(buf); i++)
		buf[i] = i;
	regs_init(r);
	r->x[1] = (uintptr_t)buf + UNALIGNED_START;
	window_pte = pte_with_index(index);
	f->regs = *r;
	f->elr = 0x1000;
	f->far = (uintptr_t)buf + UNALIGNED_START + insn_offset;
}

/* The rule gives a writable write-combining window the bulk attribute. */
static int
index_the_rule_gives(void)
{
	struct pcie_attrs a;

	pcie_machdep_attrs_arm64(&a);
	return (pcie_memattr_policy(&a, a.write_combining,
	    PCIE_ACCESS_READ_WRITE, false, true));
}

/* An unaligned load from a window of the bulk attribute is emulated. */
ATF_TC_WITHOUT_HEAD(unaligned_load_from_a_bulk_window_is_emulated);
ATF_TC_BODY(unaligned_load_from_a_bulk_window_is_emulated, tc)
{
	struct af_fault f;
	struct af_regs r;

	window_init(&f, &r, VM_MEMATTR_DEVICE_BULK, ACCESS_OFFSET);
	ATF_CHECK_EQ(af_fixup_fault(&f, INSN_LDR_X0_X1_8, ZVA_BYTES,
	    window_is_bulk, NULL, NULL), 1);
	/* Bytes 9 to 16 of the window, little endian, and the step over. */
	ATF_CHECK_EQ(f.regs.x[0], 0x100f0e0d0c0b0a09ULL);
	ATF_CHECK_EQ(f.elr, 0x1000 + AF_INSN_BYTES);
}

/* An unaligned store to a window of the bulk attribute is emulated. */
ATF_TC_WITHOUT_HEAD(unaligned_store_to_a_bulk_window_is_emulated);
ATF_TC_BODY(unaligned_store_to_a_bulk_window_is_emulated, tc)
{
	struct af_fault f;
	struct af_regs r;

	window_init(&f, &r, VM_MEMATTR_DEVICE_BULK, ACCESS_OFFSET);
	f.regs.x[0] = 0x1122334455667788ULL;
	ATF_CHECK_EQ(af_fixup_fault(&f, INSN_STR_X0_X1_8, ZVA_BYTES,
	    window_is_bulk, NULL, NULL), 1);
	ATF_CHECK_EQ(buf[UNALIGNED_START + ACCESS_OFFSET], 0x88);
	ATF_CHECK_EQ(buf[UNALIGNED_START + ACCESS_OFFSET + ACCESS_BYTES - 1],
	    0x11);
	/* The bytes around the store are not touched. */
	ATF_CHECK_EQ(buf[UNALIGNED_START + ACCESS_OFFSET - 1],
	    UNALIGNED_START + ACCESS_OFFSET - 1);
	ATF_CHECK_EQ(buf[UNALIGNED_START + ACCESS_OFFSET + ACCESS_BYTES],
	    UNALIGNED_START + ACCESS_OFFSET + ACCESS_BYTES);
	ATF_CHECK_EQ(f.elr, 0x1000 + AF_INSN_BYTES);
}

/*
 * The same accesses to a window that has the plain Device attribute are not
 * emulated: the fault is the kernel's panic.  This is what the bulk attribute
 * is for, and what every window gets without it.
 */
ATF_TC_WITHOUT_HEAD(unaligned_access_to_a_plain_device_window_is_refused);
ATF_TC_BODY(unaligned_access_to_a_plain_device_window_is_refused, tc)
{
	struct af_fault f;
	struct af_regs r;

	window_init(&f, &r, VM_MEMATTR_DEVICE, ACCESS_OFFSET);
	ATF_CHECK_EQ(af_fixup_fault(&f, INSN_LDR_X0_X1_8, ZVA_BYTES,
	    window_is_bulk, NULL, NULL), 0);
	ATF_CHECK_EQ(af_fixup_fault(&f, INSN_STR_X0_X1_8, ZVA_BYTES,
	    window_is_bulk, NULL, NULL), 0);
	/* Nothing was touched: the registers, the window and the pc. */
	ATF_CHECK_EQ(f.regs.x[0], r.x[0]);
	ATF_CHECK_EQ(buf[UNALIGNED_START + ACCESS_OFFSET],
	    UNALIGNED_START + ACCESS_OFFSET);
	ATF_CHECK_EQ(f.elr, 0x1000);
}

/*
 * An access that starts in a bulk window and ends in a page that is not one is
 * refused, and nothing is touched: every byte of the access is checked, not
 * only the faulting address.
 */
ATF_TC_WITHOUT_HEAD(access_that_ends_in_a_plain_window_is_refused);
ATF_TC_BODY(access_that_ends_in_a_plain_window_is_refused, tc)
{
	struct af_fault f;
	struct af_regs r;

	window_init(&f, &r, VM_MEMATTR_DEVICE_BULK, ACCESS_OFFSET);
	/* The fault address and the first byte are bulk, the last is not. */
	window_plain_from = (uintptr_t)buf + UNALIGNED_START + ACCESS_OFFSET +
	    ACCESS_BYTES - 1;
	f.regs.x[0] = 0x1122334455667788ULL;
	ATF_CHECK_EQ(af_fixup_fault(&f, INSN_STR_X0_X1_8, ZVA_BYTES,
	    window_is_bulk, NULL, NULL), 0);
	ATF_CHECK_EQ(buf[UNALIGNED_START + ACCESS_OFFSET],
	    UNALIGNED_START + ACCESS_OFFSET);
	ATF_CHECK_EQ(f.elr, 0x1000);
}

/*
 * The rule, the entry and the emulator agree: the attribute that the rule
 * gives a writable write-combining window on arm64 is the one that the fixup
 * emulates, and not the plain Device attribute.
 */
ATF_TC_WITHOUT_HEAD(the_rule_gives_a_writable_window_what_the_fixup_emulates);
ATF_TC_BODY(the_rule_gives_a_writable_window_what_the_fixup_emulates, tc)
{
	struct af_fault f;
	struct af_regs r;

	ATF_CHECK_EQ(index_the_rule_gives(), VM_MEMATTR_DEVICE_BULK);
	ATF_CHECK(index_the_rule_gives() != VM_MEMATTR_DEVICE);
	window_init(&f, &r, index_the_rule_gives(), ACCESS_OFFSET);
	ATF_CHECK_EQ(af_fixup_fault(&f, INSN_STR_X0_X1_8, ZVA_BYTES,
	    window_is_bulk, NULL, NULL), 1);
	window_init(&f, &r, index_the_rule_gives(), ACCESS_OFFSET);
	ATF_CHECK_EQ(af_fixup_fault(&f, INSN_LDR_X0_X1_8, ZVA_BYTES,
	    window_is_bulk, NULL, NULL), 1);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, unaligned_load_from_a_bulk_window_is_emulated);
	ATF_TP_ADD_TC(tp, unaligned_store_to_a_bulk_window_is_emulated);
	ATF_TP_ADD_TC(tp, unaligned_access_to_a_plain_device_window_is_refused);
	ATF_TP_ADD_TC(tp, access_that_ends_in_a_plain_window_is_refused);
	ATF_TP_ADD_TC(tp,
	    the_rule_gives_a_writable_window_what_the_fixup_emulates);
	return (atf_no_error());
}
