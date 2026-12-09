/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Adversarial tests for the 32-bit configuration reads of the generic PCIe host
 * bridge: every register at every width, garbage register bits, the widths that
 * are not supported, the aligned reads off and on, and the misaligned reads.
 */

#include <sys/param.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <atf-c.h>

#include "pci_host_generic_userland.h"

#include "weird_pci_common.h"

/*
 * Every (register, width) of the 4 KiB space, for several random spaces,
 * through the extractor, against the byte array.
 */
ATF_TC_WITHOUT_HEAD(weird_extract_every_register_every_width);
ATF_TC_BODY(weird_extract_every_register_every_width, tc)
{
	struct window w;
	u_int reg, s, k;

	rng_seed();
	for (s = 0; s < RANDOM_SPACES; s++) {
		window_fill(&w);
		for (reg = 0; reg < CONFIG_SPACE_SIZE; reg++)
			for (k = 0; k < nitems(widths); k++)
				ATF_CHECK_MSG(pcie_ecam_extract(
				    dword_of(&w, reg), reg, widths[k]) ==
				    expected_in_dword(&w, reg, widths[k]),
				    "seed 0x%jx space %u reg 0x%x width %d",
				    (uintmax_t)seed_used, s, reg, widths[k]);
	}
}

/*
 * The register offset carries more than the lane: whatever its upper bits are
 * (a register is a u_int, the caller may pass garbage in them), only the low
 * two bits select the lane.
 */
ATF_TC_WITHOUT_HEAD(weird_extract_garbage_register_bits);
ATF_TC_BODY(weird_extract_garbage_register_bits, tc)
{
	uint32_t dword, reg;
	u_int i, k;

	rng_seed();
	for (i = 0; i < RANDOM_CASES; i++) {
		dword = rng_u32();
		reg = rng_u32();
		for (k = 0; k < nitems(widths); k++) {
			ATF_CHECK_EQ(pcie_ecam_extract(dword, reg, widths[k]),
			    pcie_ecam_extract(dword, reg % DWORD_BYTES,
			    widths[k]));
		}
	}
	/* The widest registers: the last u_int, and the last of each lane. */
	ATF_CHECK_EQ(pcie_ecam_extract(0x04030201U, UINT32_MAX, BYTE_BYTES),
	    0x04U);
	ATF_CHECK_EQ(pcie_ecam_extract(0x04030201U, UINT32_MAX, WORD_BYTES),
	    PCIE_ECAM_READ_FAILED);
	ATF_CHECK_EQ(pcie_ecam_extract(0x04030201U, UINT32_MAX - 3,
	    DWORD_BYTES), 0x04030201U);
}

/*
 * The widths: only 1, 2 and 4 are widths. Every other value, from well below
 * zero to well above a dword, reads as all-ones, at every lane, in the
 * extractor and in the reader; and the reader does not touch the window for it.
 */
ATF_TC_WITHOUT_HEAD(weird_unsupported_widths);
ATF_TC_BODY(weird_unsupported_widths, tc)
{
	static const int huge[] = { INT32_MIN, INT32_MIN + 1, INT32_MAX,
	    INT32_MAX - 1 };
	struct window w;
	int width;
	u_int lane, i;

	rng_seed();
	window_fill(&w);
	for (width = WIDTH_SWEEP_LOW; width <= WIDTH_SWEEP_HIGH; width++) {
		if (width == BYTE_BYTES || width == WORD_BYTES ||
		    width == DWORD_BYTES)
			continue;
		for (lane = 0; lane < DWORD_BYTES; lane++) {
			ATF_CHECK_EQ(pcie_ecam_extract(0, lane, width),
			    PCIE_ECAM_READ_FAILED);
			w.reads = 0;
			ATF_CHECK_EQ(pcie_ecam_read(PCIE_ECAM_MODE_AS_ASKED,
			    window_rd, &w, lane, width),
			    PCIE_ECAM_READ_FAILED);
			ATF_CHECK_EQ(pcie_ecam_read(
			    PCIE_ECAM_MODE_ALIGNED_DWORD, window_rd, &w, lane,
			    width), PCIE_ECAM_READ_FAILED);
			ATF_CHECK_EQ(w.reads, 0);
		}
	}
	for (i = 0; i < nitems(huge); i++) {
		w.reads = 0;
		ATF_CHECK_EQ(pcie_ecam_extract(0, 0, huge[i]),
		    PCIE_ECAM_READ_FAILED);
		ATF_CHECK_EQ(pcie_ecam_read(PCIE_ECAM_MODE_ALIGNED_DWORD,
		    window_rd, &w, 0, huge[i]), PCIE_ECAM_READ_FAILED);
		ATF_CHECK_EQ(w.reads, 0);
	}
	/* Zero all-ones data does not look like a failure by accident. */
	ATF_CHECK(pcie_ecam_extract(0, 0, BYTE_BYTES) != PCIE_ECAM_READ_FAILED);
}

/*
 * The reader with the aligned dword reads: every (register, width) of the
 * space, on a window whose narrow reads are garbage, gives the bytes of the
 * array.
 */
ATF_TC_WITHOUT_HEAD(weird_read_32bit_every_register_every_width);
ATF_TC_BODY(weird_read_32bit_every_register_every_width, tc)
{
	struct window w;
	uint64_t base;
	u_int reg, s, k;
	uint32_t got;

	rng_seed();
	for (s = 0; s < RANDOM_SPACES; s++) {
		window_fill(&w);
		w.broken = 1;
		/* The upper bits of the offset: bus, device, function. */
		base = ((uint64_t)(rng_u32() & ECAM_BUS_MASK) <<
		    ECAM_BUS_SHIFT) |
		    ((uint64_t)(rng_u32() & ECAM_DEVICE_MASK) <<
		    ECAM_DEVICE_SHIFT) |
		    ((uint64_t)(rng_u32() & ECAM_FUNCTION_MASK) <<
		    ECAM_FUNCTION_SHIFT);
		if ((s & 1) != 0)
			base |= ECAM_OFFSET_HIGH_BIT;
		for (reg = 0; reg < CONFIG_SPACE_SIZE; reg++)
			for (k = 0; k < nitems(widths); k++) {
				w.reads = 0;
				w.wide_misaligned = 0;
				got = pcie_ecam_read(
				    PCIE_ECAM_MODE_ALIGNED_DWORD, window_rd,
				    &w, base + reg, widths[k]);
				ATF_CHECK_MSG(got == expected_in_dword(&w, reg,
				    widths[k]), "seed 0x%jx reg 0x%x width %d "
				    "got 0x%x", (uintmax_t)seed_used, reg,
				    widths[k], got);
				ATF_CHECK_EQ(w.reads, 1);
				ATF_CHECK_EQ(w.last_width, DWORD_BYTES);
				ATF_CHECK_EQ(w.last_offset,
				    (base + reg) & ~(uint64_t)(DWORD_BYTES - 1));
				ATF_CHECK_EQ(w.wide_misaligned, 0);
			}
	}
}

/*
 * The reader as asked, on a window that is correct for every width: exactly the
 * read that was asked for, at the offset asked for, and the value of the
 * window, at every register and width.
 */
ATF_TC_WITHOUT_HEAD(weird_read_32bit_off_is_stock);
ATF_TC_BODY(weird_read_32bit_off_is_stock, tc)
{
	struct window w;
	u_int reg, k;
	uint32_t got;

	rng_seed();
	window_fill(&w);
	for (reg = 0; reg < CONFIG_SPACE_SIZE; reg++)
		for (k = 0; k < nitems(widths); k++) {
			w.reads = 0;
			got = pcie_ecam_read(PCIE_ECAM_MODE_AS_ASKED,
			    window_rd, &w, reg, widths[k]);
			ATF_CHECK_EQ(got, reference_value(&w, reg, widths[k]));
			ATF_CHECK_EQ(w.reads, 1);
			ATF_CHECK_EQ(w.last_width, widths[k]);
			ATF_CHECK_EQ(w.last_offset, reg);
		}
}

/*
 * Two host bridges, two modes: each softc reads with its own mode, and neither
 * leaks into the other, in either order and at every width.  The words of the
 * modes are the ones that the sysctl of a bridge shows, one of the listed
 * values, and a value that is not a mode has a word that is not listed.
 */
ATF_TC_WITHOUT_HEAD(weird_two_host_bridges_read_independently);
ATF_TC_BODY(weird_two_host_bridges_read_independently, tc)
{
	struct generic_pcie_core_softc bridge[2];
	struct window w;
	char list[64];
	u_int i, k, order;

	rng_seed();
	window_fill(&w);
	w.broken = 1;
	memset(bridge, 0, sizeof(bridge));
	bridge[0].ecam_read_mode = PCIE_ECAM_MODE_ALIGNED_DWORD;
	bridge[1].ecam_read_mode = PCIE_ECAM_MODE_AS_ASKED;
	for (order = 0; order < nitems(bridge); order++)
		for (i = 0; i < nitems(bridge); i++)
			for (k = 0; k < nitems(widths); k++) {
				u_int b = (i + order) % nitems(bridge);

				w.reads = 0;
				(void)pcie_ecam_read(bridge[b].ecam_read_mode,
				    window_rd, &w, REGISTER_SAMPLE, widths[k]);
				ATF_CHECK_EQ(w.last_width,
				    b == 0 ? DWORD_BYTES : widths[k]);
			}
	ATF_CHECK_STREQ(pcie_ecam_mode_word(PCIE_ECAM_MODE_AS_ASKED),
	    "as_asked");
	ATF_CHECK_STREQ(pcie_ecam_mode_word(PCIE_ECAM_MODE_ALIGNED_DWORD),
	    "aligned_dword");
	/* The list is exactly the words of the modes, in the order of the enum. */
	snprintf(list, sizeof(list), "%s %s",
	    pcie_ecam_mode_word(PCIE_ECAM_MODE_AS_ASKED),
	    pcie_ecam_mode_word(PCIE_ECAM_MODE_ALIGNED_DWORD));
	ATF_CHECK_STREQ(PCIE_ECAM_MODE_VALUES, list);
	ATF_CHECK(strstr(PCIE_ECAM_MODE_VALUES,
	    pcie_ecam_mode_word((enum pcie_ecam_mode)RANDOM_CASES)) == NULL);
}

/*
 * A dword read at a lane that is not the first is all-ones, and the window is
 * read before it is known: the read is still made, once, aligned.
 */
ATF_TC_WITHOUT_HEAD(weird_misaligned_dword_with_the_32bit);
ATF_TC_BODY(weird_misaligned_dword_with_the_32bit, tc)
{
	struct window w;
	u_int lane;

	rng_seed();
	window_fill(&w);
	w.broken = 1;
	for (lane = 1; lane < DWORD_BYTES; lane++) {
		w.reads = 0;
		ATF_CHECK_EQ(pcie_ecam_read(PCIE_ECAM_MODE_ALIGNED_DWORD,
		    window_rd, &w, REGISTER_SAMPLE + lane, DWORD_BYTES),
		    PCIE_ECAM_READ_FAILED);
		ATF_CHECK_EQ(w.wide_misaligned, 0);
		ATF_CHECK_EQ(w.reads, 1);
	}
	/* The first lane is a dword. */
	ATF_CHECK_EQ(pcie_ecam_read(PCIE_ECAM_MODE_ALIGNED_DWORD, window_rd, &w,
	    REGISTER_SAMPLE, DWORD_BYTES), reference_value(&w, REGISTER_SAMPLE,
	    DWORD_BYTES));
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_extract_every_register_every_width);
	ATF_TP_ADD_TC(tp, weird_extract_garbage_register_bits);
	ATF_TP_ADD_TC(tp, weird_unsupported_widths);
	ATF_TP_ADD_TC(tp, weird_read_32bit_every_register_every_width);
	ATF_TP_ADD_TC(tp, weird_read_32bit_off_is_stock);
	ATF_TP_ADD_TC(tp, weird_two_host_bridges_read_independently);
	ATF_TP_ADD_TC(tp, weird_misaligned_dword_with_the_32bit);
	return (atf_no_error());
}
