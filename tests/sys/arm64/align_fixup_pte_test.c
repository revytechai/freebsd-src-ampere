/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The test that a mapping is a Device mapping of a bulk window: it is read
 * from the translation table entry of the kernel, not asked of the MMU, so
 * that strict register mappings of the same Device type are not emulated.
 */

#include <sys/param.h>

#include <stdint.h>

#include <atf-c.h>

#include "align_fixup_emul.h"

/* Attribute indices of the made-up kernel: the bulk one, and the others. */
#define	INDEX_BULK		6
#define	INDEX_DEVICE		4
#define	INDEX_NORMAL		2
#define	INDEX_LAST		7

/* The bits of an entry that the test does not look at: output address, AF. */
#define	OTHER_BITS		0x0060000012345400ULL

static uint64_t
entry(uint64_t valid, uint64_t index, uint64_t read_only)
{

	return (OTHER_BITS | valid | (index << AF_PTE_ATTRINDX_SHIFT) |
	    read_only);
}

/* An entry that is not valid maps nothing, whatever else it says. */
ATF_TC_WITHOUT_HEAD(pte_invalid_is_not_bulk);
ATF_TC_BODY(pte_invalid_is_not_bulk, tc)
{

	ATF_CHECK(!af_pte_is_bulk(entry(0, INDEX_BULK, 0), 0, INDEX_BULK));
	ATF_CHECK(!af_pte_is_bulk(entry(0, INDEX_BULK, 0), 1, INDEX_BULK));
	ATF_CHECK(!af_pte_is_bulk(0, 0, INDEX_BULK));
}

/* Only the attribute index of the bulk windows counts, of all eight. */
ATF_TC_WITHOUT_HEAD(pte_other_index_is_not_bulk);
ATF_TC_BODY(pte_other_index_is_not_bulk, tc)
{
	uint64_t index;

	for (index = 0; index <= INDEX_LAST; index++) {
		ATF_CHECK_EQ_MSG(af_pte_is_bulk(entry(AF_PTE_VALID, index, 0),
		    0, INDEX_BULK), index == INDEX_BULK, "index %ju",
		    (uintmax_t)index);
		ATF_CHECK_EQ_MSG(af_pte_is_bulk(entry(AF_PTE_VALID, index, 0),
		    1, INDEX_BULK), index == INDEX_BULK, "index %ju",
		    (uintmax_t)index);
	}
	/* Two Device indices of one type are told apart by the index. */
	ATF_CHECK(!af_pte_is_bulk(entry(AF_PTE_VALID, INDEX_DEVICE, 0), 1,
	    INDEX_BULK));
	ATF_CHECK(!af_pte_is_bulk(entry(AF_PTE_VALID, INDEX_NORMAL, 0), 1,
	    INDEX_BULK));
}

/* A read only entry is a bulk window to read, and not to write. */
ATF_TC_WITHOUT_HEAD(pte_read_only_refuses_a_write);
ATF_TC_BODY(pte_read_only_refuses_a_write, tc)
{

	ATF_CHECK(af_pte_is_bulk(entry(AF_PTE_VALID, INDEX_BULK,
	    AF_PTE_READ_ONLY), 0, INDEX_BULK));
	ATF_CHECK(!af_pte_is_bulk(entry(AF_PTE_VALID, INDEX_BULK,
	    AF_PTE_READ_ONLY), 1, INDEX_BULK));
}

/* A writable entry of the bulk index is one for reads and writes. */
ATF_TC_WITHOUT_HEAD(pte_writable_is_bulk_both_ways);
ATF_TC_BODY(pte_writable_is_bulk_both_ways, tc)
{

	ATF_CHECK(af_pte_is_bulk(entry(AF_PTE_VALID, INDEX_BULK, 0), 0,
	    INDEX_BULK));
	ATF_CHECK(af_pte_is_bulk(entry(AF_PTE_VALID, INDEX_BULK, 0), 1,
	    INDEX_BULK));
}

/* Bits that the test does not look at never change the answer. */
ATF_TC_WITHOUT_HEAD(pte_other_bits_do_not_matter);
ATF_TC_BODY(pte_other_bits_do_not_matter, tc)
{
	uint64_t pte = entry(AF_PTE_VALID, INDEX_BULK, 0);
	u_int bit;

	/* literal: every bit of an entry */
	for (bit = 0; bit < 64; bit++) {
		uint64_t m = 1ULL << bit;

		if ((m & (AF_PTE_VALID | AF_PTE_ATTRINDX_MASK |
		    AF_PTE_READ_ONLY)) != 0)
			continue;
		ATF_CHECK_MSG(af_pte_is_bulk(pte | m, 1, INDEX_BULK),
		    "set bit %u", bit);
		ATF_CHECK_MSG(af_pte_is_bulk(pte & ~m, 1, INDEX_BULK),
		    "clear bit %u", bit);
	}
}

/* A kernel address has bit 55 set; the entry of a user address is refused. */
#define	KERNEL_VA	0xffff000012345000ULL
#define	USER_VA		0x0000000012345000ULL

ATF_TC_WITHOUT_HEAD(kernel_pte_refuses_a_user_address);
ATF_TC_BODY(kernel_pte_refuses_a_user_address, tc)
{
	uint64_t pte = entry(AF_PTE_VALID, INDEX_BULK, 0);

	ATF_CHECK(!af_va_is_kernel(USER_VA));
	ATF_CHECK(af_va_is_kernel(KERNEL_VA));
	ATF_CHECK_EQ(af_kernel_pte(USER_VA, pte), 0);
	ATF_CHECK_EQ(af_kernel_pte(0, pte), 0);
	ATF_CHECK_EQ(af_kernel_pte(AF_VA_KERNEL_BIT - 1, pte), 0);
}

ATF_TC_WITHOUT_HEAD(kernel_pte_keeps_a_valid_kernel_entry);
ATF_TC_BODY(kernel_pte_keeps_a_valid_kernel_entry, tc)
{
	uint64_t pte = entry(AF_PTE_VALID, INDEX_BULK, 0);

	ATF_CHECK_EQ(af_kernel_pte(KERNEL_VA, pte), pte);
	ATF_CHECK_EQ(af_kernel_pte(KERNEL_VA, entry(0, INDEX_BULK, 0)), 0);
	ATF_CHECK_EQ(af_kernel_pte(KERNEL_VA, 0), 0);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, pte_invalid_is_not_bulk);
	ATF_TP_ADD_TC(tp, pte_other_index_is_not_bulk);
	ATF_TP_ADD_TC(tp, pte_read_only_refuses_a_write);
	ATF_TP_ADD_TC(tp, pte_writable_is_bulk_both_ways);
	ATF_TP_ADD_TC(tp, pte_other_bits_do_not_matter);
	ATF_TP_ADD_TC(tp, kernel_pte_refuses_a_user_address);
	ATF_TP_ADD_TC(tp, kernel_pte_keeps_a_valid_kernel_entry);
	return (atf_no_error());
}
