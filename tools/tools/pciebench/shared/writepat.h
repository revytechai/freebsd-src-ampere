/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The stores of the write test, for the tool and the kernel module alike: a
 * pattern that is a function of the position, aligned eight-byte stores,
 * aligned sixteen-byte stores (one store instruction pair of two registers),
 * and the readback that counts the words that do not hold the pattern.
 * No memcpy and no memset: their tails are unaligned stores.  The stores are
 * volatile, so the compiler keeps every one of them and in this order.
 */

#ifndef _PCIEBENCH_WRITEPAT_H_
#define	_PCIEBENCH_WRITEPAT_H_

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#endif

/* The widths of a store of the test, in bytes. */
#define	WRITE_BYTES_8		sizeof(uint64_t)
#define	WRITE_BYTES_16		sizeof(__uint128_t)
/* A sixteen-byte store covers this many eight-byte words. */
#define	WRITE_WORDS_PER_16	(WRITE_BYTES_16 / WRITE_BYTES_8)
/* The stores per iteration of the loops. */
#define	WRITE_UNROLL		8
/* The pattern: an odd multiplier spreads the position over every bit. */
#define	WRITE_PATTERN_MULTIPLIER	0x9e3779b97f4a7c15ULL
#define	WRITE_PATTERN_SEED_8	0x5ca1ab1e0ddba11ULL
#define	WRITE_PATTERN_SEED_16	0xfeedfacecafebeefULL
/* The bits of a 64-bit word that the high half of a 128-bit store starts at. */
#define	WRITE_HIGH_SHIFT	64

enum write_width {
	WRITE_WIDTH_8,
	WRITE_WIDTH_16,
	WRITE_WIDTH_COUNT,		/* the number of widths: keep last */
};

/* The input of the kernel module that allows the stores, as its words. */
enum pb_write {
	PB_WRITE_OFF,
	PB_WRITE_ON,
};
#define	PB_WRITE_VALUES		"off on"
#define	PB_WRITE_WORD_MAX	8

static inline const char *
pb_write_word(enum pb_write w)
{

	return (w == PB_WRITE_ON ? "on" : "off");
}

/* The input of a word; false for any other text. */
static inline bool
pb_write_parse(const char *text, enum pb_write *out)
{

	if (strcmp(text, "off") == 0)
		*out = PB_WRITE_OFF;
	else if (strcmp(text, "on") == 0)
		*out = PB_WRITE_ON;
	else
		return (false);
	return (true);
}

/* The drivers that leave a device's windows to the test: none, and the stub. */
static inline bool
write_driver_ok(const char *name)
{

	return (name[0] == '\0' || strcmp(name, "none") == 0 ||
	    strcmp(name, "vgapci") == 0);
}

/* The last window of a BAR: the farthest from the start of its memory. */
static inline uint64_t
write_window_offset(uint64_t barlen, uint64_t span)
{

	if (span == 0 || barlen < span)
		return (0);
	return ((barlen / span - 1) * span);
}

/* The word the test expects at a position, in eight-byte words. */
static inline uint64_t
write_pattern(uint64_t word, uint64_t seed)
{

	return ((word + 1) * WRITE_PATTERN_MULTIPLIER ^ seed);
}

/* Eight-byte stores of the pattern; words is a multiple of the unroll. */
static inline void
write_stores_8(volatile uint64_t *p, uint64_t words, uint64_t seed)
{

	for (uint64_t i = 0; i + WRITE_UNROLL <= words; i += WRITE_UNROLL)
		for (uint64_t k = 0; k < WRITE_UNROLL; k++)
			p[i + k] = write_pattern(i + k, seed);
}

/*
 * Sixteen-byte stores of the same pattern: store j holds the words 2j (low
 * half, at the lower address) and 2j + 1.  pairs is a multiple of the unroll.
 */
static inline void
write_stores_16(volatile __uint128_t *p, uint64_t pairs, uint64_t seed)
{

	for (uint64_t i = 0; i + WRITE_UNROLL <= pairs; i += WRITE_UNROLL)
		for (uint64_t k = 0; k < WRITE_UNROLL; k++)
			p[i + k] = (__uint128_t)write_pattern(2 * (i + k),
			    seed) | ((__uint128_t)write_pattern(2 * (i + k) + 1,
			    seed) << WRITE_HIGH_SHIFT);
}

/* The words, of the first count, that do not hold the pattern. */
static inline uint64_t
write_mismatches(const volatile uint64_t *p, uint64_t words, uint64_t seed)
{
	uint64_t bad = 0;

	for (uint64_t i = 0; i < words; i++)
		if (p[i] != write_pattern(i, seed))
			bad++;
	return (bad);
}

#endif	/* _PCIEBENCH_WRITEPAT_H_ */
