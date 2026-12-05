/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Adversarial tests for the pure helpers of the generic ECAM PCIe host
 * driver: every (offset, width) of the configuration space through the
 * lane extractor and the reader against a byte array, every byte of the
 * OEM fields of the quirk table, and garbage in every field.
 *
 * The random cases are seeded and reproducible: the seed is printed, the
 * default is fixed, and PCI_QUIRKS_TEST_SEED=<number> in the environment
 * replays another one.
 */

#include <sys/param.h>
#include <sys/mman.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pci_host_generic_quirks.h"

#include <atf-c.h>

#define	SEED_ENV		"PCI_QUIRKS_TEST_SEED"
#define	SEED_DEFAULT		0x9e3779b97f4a7c15ULL
#define	RNG_MULTIPLIER		0x2545f4914f6cdd1dULL
#define	RNG_SHIFT_A		12
#define	RNG_SHIFT_B		25
#define	RNG_SHIFT_C		27
#define	RNG_HIGH_SHIFT		32

/* The size of the configuration space of a PCIe function, in bytes. */
#define	CONFIG_SPACE_SIZE	4096
/* Reads at the end of the space read past it: the array has a tail. */
#define	CONFIG_SPACE_TAIL	8
#define	DWORD_BYTES		4
#define	CONFIG_SPACE_DWORDS	(CONFIG_SPACE_SIZE / DWORD_BYTES)
#define	BITS_PER_BYTE		8
#define	WORD_BYTES		2
#define	BYTE_BYTES		1
/* The number of random cases of each kind. */
#define	RANDOM_CASES		50000
#define	RANDOM_SPACES		8
/* What the window returns for a narrow read on a platform that needs the quirk. */
#define	NARROW_GARBAGE		0xdeadbeefU
#define	MAX_READS		4
#define	WIDTH_SWEEP_LOW		(-8)
#define	WIDTH_SWEEP_HIGH	16
#define	BYTE_VALUES		256
#define	ECAM_OFFSET_HIGH_BIT	(1ULL << 40)
#define	ECAM_FUNCTION_SHIFT	12
#define	ECAM_DEVICE_SHIFT	15
#define	ECAM_BUS_SHIFT		20
#define	ECAM_BUS_MASK		0xff
#define	ECAM_DEVICE_MASK	0x1f
#define	ECAM_FUNCTION_MASK	0x7
/* A register of the space that is not at the start of it. */
#define	REGISTER_SAMPLE		0x100
#define	FLIP_BIT		0x01
#define	GUARDED_PAGES		3
#define	GUARD_PAGE		2
#define	QUIRK_BITS		(sizeof(uint32_t) * BITS_PER_BYTE)
#define	ASCII_CASE_DISTANCE	('a' - 'A')

static uint64_t rng_state;
static uint64_t seed_used;

static void
rng_seed(void)
{
	const char *s;

	s = getenv(SEED_ENV);
	seed_used = (s != NULL && *s != '\0') ? strtoull(s, NULL, 0) :
	    SEED_DEFAULT;
	if (seed_used == 0)
		seed_used = SEED_DEFAULT;
	rng_state = seed_used;
	printf("seed: 0x%jx\n", (uintmax_t)seed_used);
}

static uint64_t
rng_next(void)
{

	rng_state ^= rng_state >> RNG_SHIFT_A;
	rng_state ^= rng_state << RNG_SHIFT_B;
	rng_state ^= rng_state >> RNG_SHIFT_C;
	return (rng_state * RNG_MULTIPLIER);
}

static uint32_t
rng_u32(void)
{

	return ((uint32_t)(rng_next() >> RNG_HIGH_SHIFT));
}

/*
 * A configuration space as a byte array: the reference.  A window read of
 * any width at any offset is the little-endian value of those bytes.  A
 * window that is "broken" answers a read narrower than a dword with
 * garbage, as the platform that needs the quirk does.
 */
struct window {
	uint8_t		bytes[CONFIG_SPACE_SIZE + CONFIG_SPACE_TAIL];
	int		broken;
	int		reads;
	uint64_t	last_offset;
	int		last_width;
	int		wide_misaligned;	/* a dword read not on a dword */
};

static void
window_fill(struct window *w)
{
	u_int i;

	memset(w, 0, sizeof(*w));
	for (i = 0; i < sizeof(w->bytes); i++)
		w->bytes[i] = (uint8_t)rng_u32();
}

static uint32_t
reference_value(const struct window *w, u_int reg, int width)
{
	uint32_t v;
	int i;

	v = 0;
	for (i = width - 1; i >= 0; i--)
		v = (v << BITS_PER_BYTE) | w->bytes[reg + i];
	return (v);
}

static uint32_t
window_rd(void *arg, uint64_t offset, int width)
{
	struct window *w = arg;

	w->reads++;
	w->last_offset = offset;
	w->last_width = width;
	if (width == DWORD_BYTES && (offset % DWORD_BYTES) != 0)
		w->wide_misaligned++;
	if (w->broken && width != DWORD_BYTES)
		return (NARROW_GARBAGE);
	return (reference_value(w, (u_int)(offset % CONFIG_SPACE_SIZE),
	    width));
}

/*
 * What a register of "width" bytes at "reg" reads as through a dword read:
 * the bytes of the register where they are inside the dword, all-ones
 * where the register needs a byte of the next dword.
 */
static uint32_t
expected_in_dword(const struct window *w, u_int reg, int width)
{

	if ((reg % DWORD_BYTES) + width > DWORD_BYTES)
		return (PCIE_ECAM_READ_FAILED);
	return (reference_value(w, reg, width));
}

/* A dword of the window, as the quirk reads it. */
static uint32_t
dword_of(const struct window *w, u_int reg)
{

	return (reference_value(w, reg - (reg % DWORD_BYTES), DWORD_BYTES));
}

static const int widths[] = { BYTE_BYTES, WORD_BYTES, DWORD_BYTES };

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
 * The register offset carries more than the lane: whatever its upper
 * bits are (a register is a u_int, the caller may pass garbage in them),
 * only the low two bits select the lane.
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
 * The widths: only 1, 2 and 4 are widths.  Every other value, from well
 * below zero to well above a dword, reads as all-ones, at every lane, in
 * the extractor and in the reader; and the reader does not touch the
 * window for it.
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
			ATF_CHECK_EQ(pcie_ecam_read(0, window_rd, &w, lane,
			    width), PCIE_ECAM_READ_FAILED);
			ATF_CHECK_EQ(pcie_ecam_read(
			    PCIE_ECAM_32BIT_READ_QUIRK, window_rd, &w, lane,
			    width), PCIE_ECAM_READ_FAILED);
			ATF_CHECK_EQ(w.reads, 0);
		}
	}
	for (i = 0; i < nitems(huge); i++) {
		w.reads = 0;
		ATF_CHECK_EQ(pcie_ecam_extract(0, 0, huge[i]),
		    PCIE_ECAM_READ_FAILED);
		ATF_CHECK_EQ(pcie_ecam_read(PCIE_ECAM_32BIT_READ_QUIRK,
		    window_rd, &w, 0, huge[i]), PCIE_ECAM_READ_FAILED);
		ATF_CHECK_EQ(w.reads, 0);
	}
	/* Zero all-ones data does not look like a failure by accident. */
	ATF_CHECK(pcie_ecam_extract(0, 0, BYTE_BYTES) != PCIE_ECAM_READ_FAILED);
}

/*
 * The reader with the quirk on: every (register, width) of the space, on
 * a window whose narrow reads are garbage, gives the bytes of the array;
 * exactly one read is made, a dword, on a dword boundary, at the dword
 * that holds the register; a register that does not fit its dword is
 * all-ones.  The offset of the window is any offset: the bus, the device
 * and the function sit in the upper bits of it, and all of 64 bits are
 * kept.
 */
ATF_TC_WITHOUT_HEAD(weird_read_quirk_every_register_every_width);
ATF_TC_BODY(weird_read_quirk_every_register_every_width, tc)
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
		base = ((uint64_t)(rng_u32() & ECAM_BUS_MASK) << ECAM_BUS_SHIFT) |
		    ((uint64_t)(rng_u32() & ECAM_DEVICE_MASK) << ECAM_DEVICE_SHIFT) |
		    ((uint64_t)(rng_u32() & ECAM_FUNCTION_MASK) << ECAM_FUNCTION_SHIFT);
		if ((s & 1) != 0)
			base |= ECAM_OFFSET_HIGH_BIT;
		for (reg = 0; reg < CONFIG_SPACE_SIZE; reg++)
			for (k = 0; k < nitems(widths); k++) {
				w.reads = 0;
				w.wide_misaligned = 0;
				got = pcie_ecam_read(PCIE_ECAM_32BIT_READ_QUIRK,
				    window_rd, &w, base + reg, widths[k]);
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
 * The reader with the quirk off, on a window that is correct for every
 * width: exactly the read that was asked for, at the offset asked for, and
 * the value of the window, at every register and width.
 */
ATF_TC_WITHOUT_HEAD(weird_read_quirk_off_is_stock);
ATF_TC_BODY(weird_read_quirk_off_is_stock, tc)
{
	struct window w;
	u_int reg, k;
	uint32_t got;

	rng_seed();
	window_fill(&w);
	for (reg = 0; reg < CONFIG_SPACE_SIZE; reg++)
		for (k = 0; k < nitems(widths); k++) {
			w.reads = 0;
			got = pcie_ecam_read(0, window_rd, &w, reg,
			    widths[k]);
			ATF_CHECK_EQ(got, reference_value(&w, reg, widths[k]));
			ATF_CHECK_EQ(w.reads, 1);
			ATF_CHECK_EQ(w.last_width, widths[k]);
			ATF_CHECK_EQ(w.last_offset, reg);
		}
}

/*
 * Which quirk bits turn the dword read on: the bit of the 32-bit reads and
 * only that bit, among every single bit and among random sets of bits.
 */
ATF_TC_WITHOUT_HEAD(weird_only_one_bit_turns_the_dword_read_on);
ATF_TC_BODY(weird_only_one_bit_turns_the_dword_read_on, tc)
{
	struct window w;
	uint32_t q;
	u_int bit, i;

	rng_seed();
	window_fill(&w);
	w.broken = 1;
	for (bit = 0; bit < QUIRK_BITS; bit++) {
		q = 1U << bit;
		w.reads = 0;
		(void)pcie_ecam_read(q, window_rd, &w, 1, BYTE_BYTES);
		ATF_CHECK_EQ(w.last_width, q == PCIE_ECAM_32BIT_READ_QUIRK ?
		    DWORD_BYTES : BYTE_BYTES);
	}
	for (i = 0; i < RANDOM_CASES; i++) {
		q = rng_u32();
		(void)pcie_ecam_read(q, window_rd, &w, 1, BYTE_BYTES);
		ATF_CHECK_EQ(w.last_width,
		    (q & PCIE_ECAM_32BIT_READ_QUIRK) != 0 ? DWORD_BYTES :
		    BYTE_BYTES);
	}
	/* The quirk bits of the table are not the bit of the 32-bit reads. */
	ATF_CHECK((PCIE_ECAM_DESIGNWARE_QUIRK &
	    PCIE_ECAM_32BIT_READ_QUIRK) == 0);
	ATF_CHECK((PCIE_CUSTOM_CONFIG_SPACE_QUIRK &
	    PCIE_ECAM_32BIT_READ_QUIRK) == 0);
}

/*
 * A dword read at a lane that is not the first is all-ones, and the window
 * is read before it is known: the read is still made, once, aligned.
 */
ATF_TC_WITHOUT_HEAD(weird_misaligned_dword_with_the_quirk);
ATF_TC_BODY(weird_misaligned_dword_with_the_quirk, tc)
{
	struct window w;
	u_int lane;

	rng_seed();
	window_fill(&w);
	w.broken = 1;
	for (lane = 1; lane < DWORD_BYTES; lane++) {
		w.reads = 0;
		ATF_CHECK_EQ(pcie_ecam_read(PCIE_ECAM_32BIT_READ_QUIRK,
		    window_rd, &w, REGISTER_SAMPLE + lane, DWORD_BYTES),
		    PCIE_ECAM_READ_FAILED);
		ATF_CHECK_EQ(w.wide_misaligned, 0);
	}
	/* The first lane is a dword. */
	ATF_CHECK_EQ(pcie_ecam_read(PCIE_ECAM_32BIT_READ_QUIRK, window_rd, &w,
	    REGISTER_SAMPLE, DWORD_BYTES), reference_value(&w, REGISTER_SAMPLE, DWORD_BYTES));
}

/* The name of a table row, for the walks below. */
struct oem_row {
	const char	*oem_id;
	const char	*oem_table_id;
};

static const struct oem_row table_rows[] = {
	{ "MRVL  ", "CN9130  " },
	{ "MRVL  ", "CN913X  " },
	{ "MVEBU ", "ARMADA7K" },
	{ "MVEBU ", "ARMADA8K" },
	{ "MVEBU ", "CN9130  " },
	{ "MVEBU ", "CN9131  " },
	{ "MVEBU ", "CN9132  " },
};

/* The table, as the reference: does any row equal the ids over the full width? */
static uint32_t
reference_quirks(const char *oem_id, const char *oem_table_id)
{
	u_int i;

	for (i = 0; i < nitems(table_rows); i++)
		if (memcmp(oem_id, table_rows[i].oem_id,
		    PCI_ACPI_OEM_ID_SIZE) == 0 &&
		    memcmp(oem_table_id, table_rows[i].oem_table_id,
		    PCI_ACPI_OEM_TABLE_ID_SIZE) == 0)
			return (PCIE_ECAM_DESIGNWARE_QUIRK);
	return (0);
}

/*
 * Every byte of both OEM fields of every row, set to each of the 256
 * values: the row matches when and only when the byte is the one of the
 * row.  Exact-width: the byte before the first and after the last byte
 * of a field are the neighbours, not the field.
 */
ATF_TC_WITHOUT_HEAD(weird_oem_every_byte_of_every_row);
ATF_TC_BODY(weird_oem_every_byte_of_every_row, tc)
{
	char id[PCI_ACPI_OEM_ID_SIZE], tid[PCI_ACPI_OEM_TABLE_ID_SIZE];
	u_int r, pos, v;
	uint32_t got;

	for (r = 0; r < nitems(table_rows); r++) {
		memcpy(id, table_rows[r].oem_id, sizeof(id));
		memcpy(tid, table_rows[r].oem_table_id, sizeof(tid));
		ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid),
		    PCIE_ECAM_DESIGNWARE_QUIRK);
		for (pos = 0; pos < sizeof(id); pos++) {
			for (v = 0; v < BYTE_VALUES; v++) {
				memcpy(id, table_rows[r].oem_id, sizeof(id));
				id[pos] = (char)v;
				got = pci_acpi_oem_quirks(id, tid);
				ATF_CHECK_MSG(got == reference_quirks(id, tid),
				    "row %u id byte %u value %u", r, pos, v);
			}
		}
		memcpy(id, table_rows[r].oem_id, sizeof(id));
		for (pos = 0; pos < sizeof(tid); pos++) {
			for (v = 0; v < BYTE_VALUES; v++) {
				memcpy(tid, table_rows[r].oem_table_id,
				    sizeof(tid));
				tid[pos] = (char)v;
				got = pci_acpi_oem_quirks(id, tid);
				ATF_CHECK_MSG(got == reference_quirks(id, tid),
				    "row %u table id byte %u value %u", r, pos,
				    v);
			}
		}
	}
}

/*
 * The padding of the fields: the table spells the ids with their space
 * padding, so the unpadded, the NUL padded, the short-padded and the
 * lower case spellings are not the table.  Each is built from every row.
 */
ATF_TC_WITHOUT_HEAD(weird_oem_padding_variants);
ATF_TC_BODY(weird_oem_padding_variants, tc)
{
	char id[PCI_ACPI_OEM_ID_SIZE], tid[PCI_ACPI_OEM_TABLE_ID_SIZE];
	size_t len, pad;
	u_int r, c;

	for (r = 0; r < nitems(table_rows); r++) {
		/*
		 * The table id with its trailing spaces turned into NULs,
		 * into other characters, and shortened by one to eight.
		 */
		len = PCI_ACPI_OEM_TABLE_ID_SIZE;
		while (len > 0 && table_rows[r].oem_table_id[len - 1] == ' ')
			len--;
		memcpy(id, table_rows[r].oem_id, sizeof(id));
		for (pad = len; pad < sizeof(tid); pad++) {
			memcpy(tid, table_rows[r].oem_table_id, sizeof(tid));
			tid[pad] = '\0';
			ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
			tid[pad] = '.';
			ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
		}
		/* Every prefix padded with NULs. */
		for (pad = 0; pad < sizeof(tid); pad++) {
			memset(tid, '\0', sizeof(tid));
			memcpy(tid, table_rows[r].oem_table_id, pad);
			ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
		}
		/* Lower case and mixed case of every letter. */
		for (c = 0; c < sizeof(tid); c++) {
			memcpy(tid, table_rows[r].oem_table_id, sizeof(tid));
			if (tid[c] >= 'A' && tid[c] <= 'Z') {
				tid[c] = (char)(tid[c] + ASCII_CASE_DISTANCE);
				ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
			}
		}
		memcpy(tid, table_rows[r].oem_table_id, sizeof(tid));
		for (c = 0; c < sizeof(id); c++) {
			memcpy(id, table_rows[r].oem_id, sizeof(id));
			if (id[c] >= 'A' && id[c] <= 'Z') {
				id[c] = (char)(id[c] + ASCII_CASE_DISTANCE);
				ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
			}
		}
		/* Ids swapped between the two fields' roles. */
		memcpy(id, table_rows[r].oem_id, sizeof(id));
		memcpy(tid, table_rows[r].oem_table_id, sizeof(tid));
		memcpy(id, tid, sizeof(id));
		ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
	}
}

/*
 * Rows combine across the fields only as rows: the id of one row with the
 * table id of another is a match only where a row has both.
 */
ATF_TC_WITHOUT_HEAD(weird_oem_cross_rows);
ATF_TC_BODY(weird_oem_cross_rows, tc)
{
	u_int a, b;

	for (a = 0; a < nitems(table_rows); a++)
		for (b = 0; b < nitems(table_rows); b++)
			ATF_CHECK_EQ(pci_acpi_oem_quirks(table_rows[a].oem_id,
			    table_rows[b].oem_table_id),
			    reference_quirks(table_rows[a].oem_id,
			    table_rows[b].oem_table_id));
}

/* Garbage headers: random ids against the reference, never a false match. */
ATF_TC_WITHOUT_HEAD(weird_oem_garbage);
ATF_TC_BODY(weird_oem_garbage, tc)
{
	char id[PCI_ACPI_OEM_ID_SIZE], tid[PCI_ACPI_OEM_TABLE_ID_SIZE];
	u_int i, j, matches;

	rng_seed();
	matches = 0;
	for (i = 0; i < RANDOM_CASES; i++) {
		for (j = 0; j < sizeof(id); j++)
			id[j] = (char)rng_u32();
		for (j = 0; j < sizeof(tid); j++)
			tid[j] = (char)rng_u32();
		ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid),
		    reference_quirks(id, tid));
		/* Near misses: a real row with a few random bytes. */
		memcpy(id, table_rows[i % nitems(table_rows)].oem_id,
		    sizeof(id));
		memcpy(tid, table_rows[i % nitems(table_rows)].oem_table_id,
		    sizeof(tid));
		if ((i & 1) != 0)
			id[rng_u32() % sizeof(id)] ^= (char)(1 + rng_u32() % (BYTE_VALUES - 1));
		if ((i & 2) != 0)
			tid[rng_u32() % sizeof(tid)] ^= (char)(1 + rng_u32() % (BYTE_VALUES - 1));
		if (pci_acpi_oem_quirks(id, tid) != 0)
			matches++;
		ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid),
		    reference_quirks(id, tid));
	}
	/* The walk did reach the table: a quarter of the near misses are exact. */
	ATF_CHECK(matches > 0);
}

/*
 * The comparison reads the fields over their width and not a byte more:
 * the ids are put at the very end of a page that is followed by a page
 * that cannot be read, with no terminator.  A read past the width is a
 * fault.
 */
ATF_TC_WITHOUT_HEAD(weird_oem_reads_exactly_the_width);
ATF_TC_BODY(weird_oem_reads_exactly_the_width, tc)
{
	long page;
	char *map, *id, *tid;
	u_int r;

	page = sysconf(_SC_PAGESIZE);
	ATF_REQUIRE(page > 0);
	map = mmap(NULL, GUARDED_PAGES * page, PROT_READ | PROT_WRITE,
	    MAP_ANON | MAP_PRIVATE, -1, 0);
	ATF_REQUIRE(map != MAP_FAILED);
	/* The guard page is the last one. */
	ATF_REQUIRE_EQ(mprotect(map + GUARD_PAGE * page, page, PROT_NONE), 0);
	/* The id ends exactly at the end of page 0 ... */
	id = map + page - PCI_ACPI_OEM_ID_SIZE;
	/* ... and the table id exactly at the guard page. */
	tid = map + GUARD_PAGE * page - PCI_ACPI_OEM_TABLE_ID_SIZE;
	for (r = 0; r < nitems(table_rows); r++) {
		memcpy(id, table_rows[r].oem_id, PCI_ACPI_OEM_ID_SIZE);
		memcpy(tid, table_rows[r].oem_table_id,
		    PCI_ACPI_OEM_TABLE_ID_SIZE);
		ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid),
		    PCIE_ECAM_DESIGNWARE_QUIRK);
		/* A mismatch in the first byte stops early; in the last, late. */
		tid[PCI_ACPI_OEM_TABLE_ID_SIZE - 1] ^= FLIP_BIT;
		ATF_CHECK_EQ(pci_acpi_oem_quirks(id, tid), 0);
	}
	ATF_REQUIRE_EQ(munmap(map, GUARDED_PAGES * page), 0);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_extract_every_register_every_width);
	ATF_TP_ADD_TC(tp, weird_extract_garbage_register_bits);
	ATF_TP_ADD_TC(tp, weird_unsupported_widths);
	ATF_TP_ADD_TC(tp, weird_read_quirk_every_register_every_width);
	ATF_TP_ADD_TC(tp, weird_read_quirk_off_is_stock);
	ATF_TP_ADD_TC(tp, weird_only_one_bit_turns_the_dword_read_on);
	ATF_TP_ADD_TC(tp, weird_misaligned_dword_with_the_quirk);
	ATF_TP_ADD_TC(tp, weird_oem_every_byte_of_every_row);
	ATF_TP_ADD_TC(tp, weird_oem_padding_variants);
	ATF_TP_ADD_TC(tp, weird_oem_cross_rows);
	ATF_TP_ADD_TC(tp, weird_oem_garbage);
	ATF_TP_ADD_TC(tp, weird_oem_reads_exactly_the_width);

	return (atf_no_error());
}
