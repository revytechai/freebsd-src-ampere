/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests of the pure helpers of the generic ECAM PCIe host driver: a register
 * taken out of its dword, and the reads that go through the aligned dword.
 * See pcie_device_mappings(4) section 2.
 */

#include <sys/param.h>

#include <stdint.h>
#include <string.h>

#include <atf-c.h>

#include "pci_host_generic_userland.h"

/* Config space dword at offset 0 of an AMD 1002:1478 switch, little end. */
#define	DW_ID		0x14781002u
/* Dword at offset 8: class 0x060400, revision 0x12. */
#define	DW_CLASS	0x06040012u

ATF_TC_WITHOUT_HEAD(ecam_extract_dword);
ATF_TC_BODY(ecam_extract_dword, tc)
{

	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x00, 4), DW_ID);
	ATF_CHECK_EQ(pcie_ecam_extract(DW_CLASS, 0x08, 4), DW_CLASS);
	ATF_CHECK_EQ(pcie_ecam_extract(DW_CLASS, 0xffc, 4), DW_CLASS);
}

ATF_TC_WITHOUT_HEAD(ecam_extract_word);
ATF_TC_BODY(ecam_extract_word, tc)
{

	/* PCIR_VENDOR (0x00) and PCIR_DEVICE (0x02). */
	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x00, 2), 0x1002u);
	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x02, 2), 0x1478u);
	/* PCIR_SUBCLASS/PCIR_CLASS as a word at 0x0a. */
	ATF_CHECK_EQ(pcie_ecam_extract(DW_CLASS, 0x0a, 2), 0x0604u);
	/* Only the low two bits of the offset select the lane. */
	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x102, 2), 0x1478u);
}

ATF_TC_WITHOUT_HEAD(ecam_extract_byte);
ATF_TC_BODY(ecam_extract_byte, tc)
{

	ATF_CHECK_EQ(pcie_ecam_extract(0xddccbbaau, 0x0, 1), 0xaau);
	ATF_CHECK_EQ(pcie_ecam_extract(0xddccbbaau, 0x1, 1), 0xbbu);
	ATF_CHECK_EQ(pcie_ecam_extract(0xddccbbaau, 0x2, 1), 0xccu);
	ATF_CHECK_EQ(pcie_ecam_extract(0xddccbbaau, 0x3, 1), 0xddu);
	/* PCIR_REVID, PCIR_PROGIF, PCIR_SUBCLASS, PCIR_CLASS. */
	ATF_CHECK_EQ(pcie_ecam_extract(DW_CLASS, 0x08, 1), 0x12u);
	ATF_CHECK_EQ(pcie_ecam_extract(DW_CLASS, 0x09, 1), 0x00u);
	ATF_CHECK_EQ(pcie_ecam_extract(DW_CLASS, 0x0a, 1), 0x04u);
	ATF_CHECK_EQ(pcie_ecam_extract(DW_CLASS, 0x0b, 1), 0x06u);
}

ATF_TC_WITHOUT_HEAD(ecam_extract_every_lane);
ATF_TC_BODY(ecam_extract_every_lane, tc)
{
	uint32_t dw;
	u_int reg;

	/* Every byte of every dword of a 4 KiB config space. */
	for (reg = 0; reg <= 0xfff; reg++) {
		dw = 0x01010101u * (reg & ~3u) ^ 0xa5c3e1f0u;
		ATF_CHECK_EQ(pcie_ecam_extract(dw, reg, 1),
		    (dw >> ((reg & 3) * 8)) & 0xff);
		if ((reg & 3) != 3)
			ATF_CHECK_EQ(pcie_ecam_extract(dw, reg, 2),
			    (dw >> ((reg & 3) * 8)) & 0xffff);
		if ((reg & 3) == 0)
			ATF_CHECK_EQ(pcie_ecam_extract(dw, reg, 4), dw);
	}
}

ATF_TC_WITHOUT_HEAD(ecam_extract_misaligned);
ATF_TC_BODY(ecam_extract_misaligned, tc)
{

	/* A word at lane 1 is inside the dword. */
	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x01, 2), 0x7810u);
	/* A word or dword that would cross its dword reads as all-ones. */
	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x03, 2), ~0u);
	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x103, 2), ~0u);
	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x01, 4), ~0u);
	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x02, 4), ~0u);
	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x03, 4), ~0u);
	/* Unsupported widths. */
	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x00, 0), ~0u);
	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x00, 3), ~0u);
	ATF_CHECK_EQ(pcie_ecam_extract(DW_ID, 0x00, 8), ~0u);
}

/*
 * A fake ECAM window: every aligned read returns the same dword, and every
 * read is recorded, with its offset and its width.  A sub-dword read of the
 * window returns a wrong value, as on a platform that needs the dword reads.
 */
struct fake_ecam {
	uint64_t	off[8];
	int		width[8];
	int		n;
};

static uint32_t
fake_rd(void *arg, uint64_t offset, int width)
{
	struct fake_ecam *f = arg;
	uint32_t dword = 0x44332211;	/* lanes 0x11 0x22 0x33 0x44 */

	f->off[f->n] = offset;
	f->width[f->n++] = width;
	if (width != 4)
		return (0xdead);	/* what a bad sub-dword read returns */
	return (dword);
}

/* With the aligned reads every read is the dword, whatever the width. */
ATF_TC_WITHOUT_HEAD(ecam_read_32bit_on);
ATF_TC_BODY(ecam_read_32bit_on, tc)
{
	struct fake_ecam f = { .n = 0 };
	enum pcie_ecam_mode mode = PCIE_ECAM_MODE_ALIGNED_DWORD;

	ATF_CHECK_EQ(pcie_ecam_read(mode, fake_rd, &f, 0x1002, 1), 0x33);
	ATF_CHECK_EQ(f.n, 1);
	ATF_CHECK_EQ(f.off[0], 0x1000);
	ATF_CHECK_EQ(f.width[0], 4);
	ATF_CHECK_EQ(pcie_ecam_read(mode, fake_rd, &f, 0x1002, 2), 0x4433);
	ATF_CHECK_EQ(f.off[1], 0x1000);
	ATF_CHECK_EQ(f.width[1], 4);
	ATF_CHECK_EQ(pcie_ecam_read(mode, fake_rd, &f, 0x1000, 4),
	    0x44332211);
	ATF_CHECK_EQ(f.width[2], 4);
	/*
	 * The lane comes from the offset alone.  A word at lane 3 and a
	 * dword at lanes 1 to 3 are not reads the window can answer: each
	 * reads the window once and returns all ones.
	 */
	f.n = 0;
	ATF_CHECK_EQ(pcie_ecam_read(mode, fake_rd, &f, 0x1003, 2), ~0U);
	ATF_CHECK_EQ(f.n, 1);
	ATF_CHECK_EQ(f.off[0], 0x1000);
	ATF_CHECK_EQ(f.width[0], 4);
	f.n = 0;
	ATF_CHECK_EQ(pcie_ecam_read(mode, fake_rd, &f, 0x1001, 4), ~0U);
	ATF_CHECK_EQ(pcie_ecam_read(mode, fake_rd, &f, 0x1002, 4), ~0U);
	ATF_CHECK_EQ(pcie_ecam_read(mode, fake_rd, &f, 0x1003, 4), ~0U);
	ATF_CHECK_EQ(f.n, 3);
	/* The offset past the lane bits: the last register of the space. */
	f.n = 0;
	ATF_CHECK_EQ(pcie_ecam_read(mode, fake_rd, &f, 0xfff, 1), 0x44);
	ATF_CHECK_EQ(f.off[0], 0xffc);
	/* A lane taken from the offset, whatever its upper bits. */
	ATF_CHECK_EQ(pcie_ecam_lane(0x123456789abcdef1ULL), 1);
	ATF_CHECK_EQ(pcie_ecam_lane(UINT64_MAX), PCIE_ECAM_LANE_3);
	ATF_CHECK_EQ(pcie_ecam_lane(0x1000), PCIE_ECAM_LANE_0);
	/* An unsupported width reads all-ones without touching the window. */
	f.n = 0;
	ATF_CHECK_EQ(pcie_ecam_read(mode, fake_rd, &f, 0x1000, 3), ~0U);
	ATF_CHECK_EQ(f.n, 0);
}

/* Without them the read is exactly as asked: stock behaviour. */
ATF_TC_WITHOUT_HEAD(ecam_read_32bit_off);
ATF_TC_BODY(ecam_read_32bit_off, tc)
{
	struct fake_ecam f = { .n = 0 };
	enum pcie_ecam_mode mode = PCIE_ECAM_MODE_AS_ASKED;
	struct generic_pcie_core_softc sc;
	int w, i = 0;

	for (w = 1; w <= 4; w *= 2) {
		pcie_ecam_read(mode, fake_rd, &f, 0x1003, w);
		ATF_CHECK_EQ(f.off[i], 0x1003);
		ATF_CHECK_EQ(f.width[i], w);
		i++;
	}
	ATF_CHECK_EQ(f.n, 3);
	ATF_CHECK_EQ(pcie_ecam_read(mode, fake_rd, &f, 0x1000, 2), 0xdead);
	/* A host bridge that declares no mode gets the stock read. */
	f.n = 0;
	memset(&sc, 0, sizeof(sc));
	ATF_CHECK_EQ(sc.ecam_read_mode, PCIE_ECAM_MODE_AS_ASKED);
	pcie_ecam_read(sc.ecam_read_mode, fake_rd, &f, 0x1001, 1);
	ATF_CHECK_EQ(f.width[0], 1);
	ATF_CHECK_EQ(f.off[0], 0x1001);
	/* Unsupported widths read all-ones without touching the window. */
	f.n = 0;
	ATF_CHECK_EQ(pcie_ecam_read(mode, fake_rd, &f, 0x1000, 3), ~0U);
	ATF_CHECK_EQ(f.n, 0);
}

/* A mode that is not one of the two reads all-ones, and touches nothing. */
ATF_TC_WITHOUT_HEAD(ecam_read_invalid_mode);
ATF_TC_BODY(ecam_read_invalid_mode, tc)
{
	struct fake_ecam f = { .n = 0 };
	static const int invalid[] = { -1, 2, 99, INT32_MAX };
	size_t i;
	int w;

	for (i = 0; i < nitems(invalid); i++)
		for (w = 1; w <= 4; w *= 2)
			ATF_CHECK_EQ(pcie_ecam_read(
			    (enum pcie_ecam_mode)invalid[i], fake_rd, &f,
			    0x1000, w), PCIE_ECAM_READ_FAILED);
	ATF_CHECK_EQ(f.n, 0);
}

/*
 * As asked, which every host bridge is that no platform says otherwise of, is
 * one read of the window at the offset and the width that were asked, at every
 * offset of the space, and what the window answers is what the caller gets:
 * the read that amd64 makes of every configuration register.
 */
ATF_TC_WITHOUT_HEAD(as_asked_makes_one_read_at_the_asked_offset_and_width);
ATF_TC_BODY(as_asked_makes_one_read_at_the_asked_offset_and_width, tc)
{
	static const int widths[] = { 1, 2, 4 };
	struct fake_ecam f = { .n = 0 };
	uint32_t got;
	uint64_t off;
	size_t i;

	for (i = 0; i < nitems(widths); i++)
		for (off = 0; off <= 0xfff; off++) {
			f.n = 0;
			got = pcie_ecam_read(PCIE_ECAM_MODE_AS_ASKED, fake_rd,
			    &f, off, widths[i]);
			ATF_REQUIRE_EQ(f.n, 1);
			ATF_REQUIRE_EQ(f.off[0], off);
			ATF_REQUIRE_EQ(f.width[0], widths[i]);
			ATF_REQUIRE_EQ(got, widths[i] == 4 ? 0x44332211u :
			    0xdeadu);
		}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, ecam_extract_dword);
	ATF_TP_ADD_TC(tp, ecam_extract_word);
	ATF_TP_ADD_TC(tp, ecam_extract_byte);
	ATF_TP_ADD_TC(tp, ecam_extract_every_lane);
	ATF_TP_ADD_TC(tp, ecam_extract_misaligned);
	ATF_TP_ADD_TC(tp, ecam_read_32bit_on);
	ATF_TP_ADD_TC(tp, ecam_read_32bit_off);
	ATF_TP_ADD_TC(tp, ecam_read_invalid_mode);
	ATF_TP_ADD_TC(tp, as_asked_makes_one_read_at_the_asked_offset_and_width);

	return (atf_no_error());
}
