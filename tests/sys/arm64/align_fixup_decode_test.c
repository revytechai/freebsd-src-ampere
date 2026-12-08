/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the instruction half of the alignment fault fixup: the piecewise
 * little-endian memory access, sign extension, register-offset extension, the
 * wide reads, and the attribute test.
 */

#include <sys/param.h>

#include <errno.h>
#include <string.h>

#include "align_fixup_emul.h"

#include <atf-c.h>

#include "align_fixup_model.h"

ATF_TC_WITHOUT_HEAD(write_read_roundtrip);
ATF_TC_BODY(write_read_roundtrip, tc)
{
	uintptr_t a = (uintptr_t)buf;
	u_int off, n;

	for (n = 1; n <= 8; n++) {
		for (off = 0; off < 8; off++) {
			memset(buf, 0xa5, sizeof(buf));
			af_mem_write(a + off, n, 0x1122334455667788ULL);
			ATF_CHECK_EQ(af_mem_read(a + off, n),
			    n == 8 ? 0x1122334455667788ULL :
			    0x1122334455667788ULL & ((1ULL << (n * 8)) - 1));
		}
	}
}

ATF_TC_WITHOUT_HEAD(write_is_little_endian_and_exact);
ATF_TC_BODY(write_is_little_endian_and_exact, tc)
{
	memset(buf, 0xa5, sizeof(buf));
	/* An unaligned dword: bytes land in order, neighbours untouched. */
	af_mem_write((uintptr_t)buf + 3, 4, 0x04030201ULL);
	ATF_CHECK_EQ(buf[2], 0xa5);
	ATF_CHECK_EQ(buf[3], 0x01);
	ATF_CHECK_EQ(buf[4], 0x02);
	ATF_CHECK_EQ(buf[5], 0x03);
	ATF_CHECK_EQ(buf[6], 0x04);
	ATF_CHECK_EQ(buf[7], 0xa5);
}

ATF_TC_WITHOUT_HEAD(read_assembles_unaligned);
ATF_TC_BODY(read_assembles_unaligned, tc)
{
	u_int i;

	for (i = 0; i < sizeof(buf); i++)
		buf[i] = i + 1;
	ATF_CHECK_EQ(af_mem_read((uintptr_t)buf + 1, 8), 0x0908070605040302ULL);
	ATF_CHECK_EQ(af_mem_read((uintptr_t)buf + 5, 2), 0x0706ULL);
	ATF_CHECK_EQ(af_mem_read((uintptr_t)buf + 7, 4), 0x0b0a0908ULL);
}

ATF_TC_WITHOUT_HEAD(sext_widths);
ATF_TC_BODY(sext_widths, tc)
{
	ATF_CHECK_EQ(af_sext(0x80, 8), 0xffffffffffffff80ULL);
	ATF_CHECK_EQ(af_sext(0x7f, 8), 0x7fULL);
	ATF_CHECK_EQ(af_sext(0x8000, 16), 0xffffffffffff8000ULL);
	ATF_CHECK_EQ(af_sext(0x80000000ULL, 32), 0xffffffff80000000ULL);
	ATF_CHECK_EQ(af_sext(0x1ff, 9), ~0ULL);
	ATF_CHECK_EQ(af_sext(0x0ff, 9), 0xffULL);
	ATF_CHECK_EQ(af_sext(0x123456789abcdef0ULL, 64), 0x123456789abcdef0ULL);
	/* Bits above the field are ignored. */
	ATF_CHECK_EQ(af_sext(0x1ff00, 8), 0ULL);
}

ATF_TC_WITHOUT_HEAD(extend_reg_options);
ATF_TC_BODY(extend_reg_options, tc)
{
	uint64_t v = 0xfffffffe00000004ULL;

	/* UXTW */
	ATF_CHECK_EQ(af_extend_reg(v, 2, 0), 4ULL);
	/* LSL */
	ATF_CHECK_EQ(af_extend_reg(v, 3, 0), v);
	ATF_CHECK_EQ(af_extend_reg(v, 3, 2), v << 2);
	ATF_CHECK_EQ(af_extend_reg(0x80000000ULL, 6, 0),
	    0xffffffff80000000ULL);
	/* SXTX */
	ATF_CHECK_EQ(af_extend_reg(v, 7, 0), v);
	/* reserved */
	ATF_CHECK_EQ(af_extend_reg(v, 0, 0), 0ULL);
	ATF_CHECK_EQ(af_extend_reg(v, 1, 0), 0ULL);
}

/*
 * af_mem_read reads little-endian whatever the host.  (An 8-byte piece is only
 * taken at offset 0, as n is at most 8, so OR-ing it or assigning it is the
 * same value: no test can tell, and none claims to.)
 */
ATF_TC_WITHOUT_HEAD(mem_read_wide);
ATF_TC_BODY(mem_read_wide, tc)
{
	u_int i;

	for (i = 0; i < 16; i++)
		buf[i] = i + 1;
	ATF_CHECK_EQ(af_mem_read((uintptr_t)buf, 8), 0x0807060504030201ULL);
	ATF_CHECK_EQ(af_mem_read((uintptr_t)buf + 1, 8), 0x0908070605040302ULL);
}

ATF_TC_WITHOUT_HEAD(attr_device);
ATF_TC_BODY(attr_device, tc)
{
	u_int a;

	/*
	 * PAR_EL1.ATTR is the attribute encoding of MAIR_EL1, not an index:
	 * the upper nibble is 0000 for Device memory of any kind.
	 */
	ATF_CHECK(af_attr_is_device(0x00));	/* Device-nGnRnE */
	ATF_CHECK(af_attr_is_device(0x04));	/* Device-nGnRE */
	ATF_CHECK(af_attr_is_device(0x08));	/* Device-nGRE */
	ATF_CHECK(af_attr_is_device(0x0c));	/* Device-GRE */
	/* The Normal attributes are not Device. */
	ATF_CHECK(!af_attr_is_device(0x44));	/* non-cacheable */
	ATF_CHECK(!af_attr_is_device(0xbb));	/* write-through */
	ATF_CHECK(!af_attr_is_device(0xf0));	/* tagged */
	ATF_CHECK(!af_attr_is_device(0xff));	/* write-back */
	/* The boundary of the Device nibble. */
	ATF_CHECK(af_attr_is_device(0x0f));
	ATF_CHECK(!af_attr_is_device(0x10));
	for (a = 0x10; a <= 0xff; a++)
		ATF_CHECK(!af_attr_is_device(a));
	/* Bits above the attribute byte are ignored. */
	ATF_CHECK(af_attr_is_device(0x100));
	ATF_CHECK(af_attr_is_device(0x0100000000000004ULL));
	ATF_CHECK(!af_attr_is_device(0x0100000000000044ULL));
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, write_read_roundtrip);
	ATF_TP_ADD_TC(tp, write_is_little_endian_and_exact);
	ATF_TP_ADD_TC(tp, read_assembles_unaligned);
	ATF_TP_ADD_TC(tp, sext_widths);
	ATF_TP_ADD_TC(tp, extend_reg_options);
	ATF_TP_ADD_TC(tp, mem_read_wide);
	ATF_TP_ADD_TC(tp, attr_device);
	return (atf_no_error());
}
