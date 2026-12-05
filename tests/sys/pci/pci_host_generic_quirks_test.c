/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the pure helpers of the generic ECAM PCIe host driver: the
 * ACPI MCFG OEM quirk table and the narrow-read extraction used by
 * controllers that only answer aligned 32-bit configuration reads.
 */

#include <sys/param.h>

#include "pci_host_generic_quirks.h"

#include <stdint.h>

#include <atf-c.h>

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
 * The table of the driver holds the host bridges that are told by their
 * own table ids.  The platforms that need the 32-bit reads are told by
 * the platform quirk registry, not by this table: the Ampere Altra is
 * one of them, and the driver keeps no row for it.
 */
ATF_TC_WITHOUT_HEAD(quirks_ampere_is_not_in_this_table);
ATF_TC_BODY(quirks_ampere_is_not_in_this_table, tc)
{

	ATF_CHECK_EQ(pci_acpi_oem_quirks("Ampere", "Altra   "), 0);
	/* Other Ampere tables (AmpereOne, eMAG) are not in it either. */
	ATF_CHECK_EQ(pci_acpi_oem_quirks("Ampere", "AmpereOn"), 0);
	ATF_CHECK_EQ(pci_acpi_oem_quirks("Ampere", "eMAG    "), 0);
}

ATF_TC_WITHOUT_HEAD(quirks_others_inert);
ATF_TC_BODY(quirks_others_inert, tc)
{

	/* Typical MCFG OEM ids of other arm64 and amd64 machines. */
	ATF_CHECK_EQ(pci_acpi_oem_quirks("ALASKA", "A M I   "), 0);
	ATF_CHECK_EQ(pci_acpi_oem_quirks("BOCHS ", "BXPC    "), 0);
	ATF_CHECK_EQ(pci_acpi_oem_quirks("AMAZON", "AMZNFACP"), 0);
	ATF_CHECK_EQ(pci_acpi_oem_quirks("NVIDIA", "TEGRA194"), 0);
	ATF_CHECK_EQ(pci_acpi_oem_quirks("HISI  ", "HIP08   "), 0);
	ATF_CHECK_EQ(pci_acpi_oem_quirks("\0\0\0\0\0\0",
	    "\0\0\0\0\0\0\0\0"), 0);
}

ATF_TC_WITHOUT_HEAD(quirks_marvell_unchanged);
ATF_TC_BODY(quirks_marvell_unchanged, tc)
{
	static const struct {
		const char *oem_id;
		const char *oem_table_id;
	} dw[] = {
		{ "MRVL  ", "CN9130  " },
		{ "MRVL  ", "CN913X  " },
		{ "MVEBU ", "ARMADA7K" },
		{ "MVEBU ", "ARMADA8K" },
		{ "MVEBU ", "CN9130  " },
		{ "MVEBU ", "CN9131  " },
		{ "MVEBU ", "CN9132  " },
	};
	size_t i;

	/* The DesignWare entries match any OEM revision, as before. */
	for (i = 0; i < nitems(dw); i++) {
		ATF_CHECK_EQ(pci_acpi_oem_quirks(dw[i].oem_id,
		    dw[i].oem_table_id), PCIE_ECAM_DESIGNWARE_QUIRK);
	}
	ATF_CHECK_EQ(pci_acpi_oem_quirks("MVEBU ", "ARMADA9K"), 0);
}

/*
 * A fake ECAM window: every aligned read returns the same dword, and every
 * read is recorded, with its offset and its width.  A sub-dword read of the
 * window returns a wrong value, as on a platform that needs the quirk.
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

/* With the quirk every read is the aligned dword, whatever the width. */
ATF_TC_WITHOUT_HEAD(ecam_read_quirk_on);
ATF_TC_BODY(ecam_read_quirk_on, tc)
{
	struct fake_ecam f = { .n = 0 };
	uint32_t q = PCIE_ECAM_32BIT_READ_QUIRK;

	ATF_CHECK_EQ(pcie_ecam_read(q, fake_rd, &f, 0x1002, 1), 0x33);
	ATF_CHECK_EQ(f.n, 1);
	ATF_CHECK_EQ(f.off[0], 0x1000);
	ATF_CHECK_EQ(f.width[0], 4);
	ATF_CHECK_EQ(pcie_ecam_read(q, fake_rd, &f, 0x1002, 2), 0x4433);
	ATF_CHECK_EQ(f.off[1], 0x1000);
	ATF_CHECK_EQ(f.width[1], 4);
	ATF_CHECK_EQ(pcie_ecam_read(q, fake_rd, &f, 0x1000, 4), 0x44332211);
	ATF_CHECK_EQ(f.width[2], 4);
	/*
	 * The lane comes from the offset alone: a word at lane 3 and a
	 * dword at lanes 1 to 3 cannot exist, read the window once, and
	 * answer all-ones.
	 */
	f.n = 0;
	ATF_CHECK_EQ(pcie_ecam_read(q, fake_rd, &f, 0x1003, 2), ~0U);
	ATF_CHECK_EQ(f.n, 1);
	ATF_CHECK_EQ(f.off[0], 0x1000);
	ATF_CHECK_EQ(f.width[0], 4);
	f.n = 0;
	ATF_CHECK_EQ(pcie_ecam_read(q, fake_rd, &f, 0x1001, 4), ~0U);
	ATF_CHECK_EQ(pcie_ecam_read(q, fake_rd, &f, 0x1002, 4), ~0U);
	ATF_CHECK_EQ(pcie_ecam_read(q, fake_rd, &f, 0x1003, 4), ~0U);
	ATF_CHECK_EQ(f.n, 3);
	/* The offset past the lane bits: the last register of the space. */
	f.n = 0;
	ATF_CHECK_EQ(pcie_ecam_read(q, fake_rd, &f, 0xfff, 1), 0x44);
	ATF_CHECK_EQ(f.off[0], 0xffc);
	/* A lane taken from the offset, whatever its upper bits. */
	ATF_CHECK_EQ(pcie_ecam_lane(0x123456789abcdef1ULL), 1);
	ATF_CHECK_EQ(pcie_ecam_lane(UINT64_MAX), PCIE_ECAM_LANE_3);
	ATF_CHECK_EQ(pcie_ecam_lane(0x1000), PCIE_ECAM_LANE_0);
	/* An unsupported width reads all-ones without touching the window. */
	f.n = 0;
	ATF_CHECK_EQ(pcie_ecam_read(q, fake_rd, &f, 0x1000, 3), ~0U);
	ATF_CHECK_EQ(f.n, 0);
}

/* Without the quirk the read is exactly as asked: stock behaviour. */
ATF_TC_WITHOUT_HEAD(ecam_read_quirk_off);
ATF_TC_BODY(ecam_read_quirk_off, tc)
{
	struct fake_ecam f = { .n = 0 };
	int w, i = 0;

	for (w = 1; w <= 4; w *= 2) {
		pcie_ecam_read(0, fake_rd, &f, 0x1003, w);
		ATF_CHECK_EQ(f.off[i], 0x1003);
		ATF_CHECK_EQ(f.width[i], w);
		i++;
	}
	ATF_CHECK_EQ(f.n, 3);
	ATF_CHECK_EQ(pcie_ecam_read(0, fake_rd, &f, 0x1000, 2), 0xdead);
	/* The other quirk bits do not turn the dword read on. */
	f.n = 0;
	pcie_ecam_read(PCIE_ECAM_DESIGNWARE_QUIRK |
	    PCIE_CUSTOM_CONFIG_SPACE_QUIRK, fake_rd, &f, 0x1001, 1);
	ATF_CHECK_EQ(f.width[0], 1);
	ATF_CHECK_EQ(f.off[0], 0x1001);
	/* Unsupported widths read all-ones without touching the window. */
	f.n = 0;
	ATF_CHECK_EQ(pcie_ecam_read(0, fake_rd, &f, 0x1000, 3), ~0U);
	ATF_CHECK_EQ(f.n, 0);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, ecam_extract_dword);
	ATF_TP_ADD_TC(tp, ecam_extract_word);
	ATF_TP_ADD_TC(tp, ecam_extract_byte);
	ATF_TP_ADD_TC(tp, ecam_extract_every_lane);
	ATF_TP_ADD_TC(tp, ecam_extract_misaligned);
	ATF_TP_ADD_TC(tp, quirks_ampere_is_not_in_this_table);
	ATF_TP_ADD_TC(tp, quirks_others_inert);
	ATF_TP_ADD_TC(tp, quirks_marvell_unchanged);
	ATF_TP_ADD_TC(tp, ecam_read_quirk_on);
	ATF_TP_ADD_TC(tp, ecam_read_quirk_off);

	return (atf_no_error());
}
