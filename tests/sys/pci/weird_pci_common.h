/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the weird tests of the PCIe host bridge quirks share: the random
 * generator, the constants of the configuration space, and the window that
 * stands for the ECAM space.
 */

#ifndef	_WEIRD_PCI_COMMON_H_
#define	_WEIRD_PCI_COMMON_H_

#include <sys/mman.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <atf-c.h>

#include "pci_host_generic_quirks.h"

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
/* What the window returns for a narrow read where the quirk is needed. */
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

static __inline void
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

static __inline uint64_t
rng_next(void)
{

	rng_state ^= rng_state >> RNG_SHIFT_A;
	rng_state ^= rng_state << RNG_SHIFT_B;
	rng_state ^= rng_state >> RNG_SHIFT_C;
	return (rng_state * RNG_MULTIPLIER);
}

static __inline uint32_t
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

static __inline void
window_fill(struct window *w)
{
	u_int i;

	memset(w, 0, sizeof(*w));
	for (i = 0; i < sizeof(w->bytes); i++)
		w->bytes[i] = (uint8_t)rng_u32();
}

static __inline uint32_t
reference_value(const struct window *w, u_int reg, int width)
{
	uint32_t v;
	int i;

	v = 0;
	for (i = width - 1; i >= 0; i--)
		v = (v << BITS_PER_BYTE) | w->bytes[reg + i];
	return (v);
}

static __inline uint32_t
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
static __inline uint32_t
expected_in_dword(const struct window *w, u_int reg, int width)
{

	if ((reg % DWORD_BYTES) + width > DWORD_BYTES)
		return (PCIE_ECAM_READ_FAILED);
	return (reference_value(w, reg, width));
}

/* A dword of the window, as the quirk reads it. */
static __inline uint32_t
dword_of(const struct window *w, u_int reg)
{

	return (reference_value(w, reg - (reg % DWORD_BYTES), DWORD_BYTES));
}

static const int widths[] = { BYTE_BYTES, WORD_BYTES, DWORD_BYTES };

#endif	/* _WEIRD_PCI_COMMON_H_ */
