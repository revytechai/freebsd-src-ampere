/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the decoder of the alignment fault fixup: random words,
 * random words of every class, every combination of the fields, and the
 * DC ZVA block sizes.
 */

#include <sys/param.h>
#include <sys/mman.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "align_fixup_emul.h"

#include <atf-c.h>

#include "weird_fixup_verdict.h"

/* Random words, most of them nothing like a load or a store. */
ATF_TC_WITHOUT_HEAD(weird_random_words);
ATF_TC_BODY(weird_random_words, tc)
{
	struct af_regs r;
	uint32_t w;
	uint64_t zva;
	unsigned long i;

	arena_setup();
	rng_seed(1);
	memset(accepted, 0, sizeof(accepted));
	for (i = 0; i < RANDOM_WORDS; i++) {
		w = rng32();
		memset(arena, (int)below(256), ARENA_SIZE);
		regs_random(&r, w);
		zva = zva_blocks[below(nitems(zva_blocks))];
		compare_case(w, &r, far_for(w, &r, zva), zva, "random");
	}
	/* Every word that is nothing is refused: the common case. */
	ATF_CHECK(refused[CLASS_NONE] > RANDOM_WORDS / 2);
}

/* Words of every class, with the fields random. */
ATF_TC_WITHOUT_HEAD(weird_random_words_of_every_class);
ATF_TC_BODY(weird_random_words_of_every_class, tc)
{
	struct af_regs r;
	uint32_t w;
	uint64_t zva;
	unsigned long i;

	arena_setup();
	rng_seed(2);
	memset(accepted, 0, sizeof(accepted));
	for (i = 0; i < RANDOM_CLASSED; i++) {
		w = classed_word(i % 5);
		memset(arena, (int)below(256), ARENA_SIZE);
		regs_random(&r, w);
		zva = zva_blocks[below(nitems(zva_blocks))];
		compare_case(w, &r, far_for(w, &r, zva), zva, "classed");
	}
	check_counts();
	ATF_CHECK(prfm_skipped > 0);
}

static const unsigned int field_regs[] = { 0, 5, 30, 31 };
static const unsigned int field_imm12s[] = { 0, 1, 7, 63, 64, 0xfff };
static const unsigned int field_imm9s[] = { 0, 1, 0x7f, 0x80, 0xff, 0x100,
    0x1ff };
static const unsigned int field_imm7s[] = { 0, 1, 0x3f, 0x40, 0x41, 0x7f };

/* One word, with the fault at the ends of the access, three times. */
static void
fields_word(uint32_t w)
{
	struct af_regs r;
	unsigned int k;

	for (k = 0; k < 3; k++) {
		memset(arena, (int)below(256), ARENA_SIZE);
		regs_random(&r, w);
		compare_case(w, &r, far_for(w, &r, 0), 0, "fields");
	}
}

/* DC ZVA: every register, every block size, the fault at each end. */
static void
fields_zva(void)
{
	struct af_regs r;
	uint32_t w;
	unsigned int rt, imm, k;

	for (rt = 0; rt < nitems(field_regs); rt++)
	for (imm = 0; imm < nitems(zva_blocks); imm++)
	for (k = 0; k < 8; k++) {
		w = DC_ZVA_BASE | field_regs[rt];
		memset(arena, (int)below(256), ARENA_SIZE);
		regs_random(&r, w);
		r.x[field_regs[rt] == REGISTER_ZERO ? 0 : field_regs[rt]] =
		    arena_base + below(ARENA_SIZE);
		compare_case(w, &r, far_for(w, &r, zva_blocks[imm]),
		    zva_blocks[imm], "fields zva");
	}
}

/*
 * The forms with an immediate: the unsigned immediate has no mode, the
 * 9-bit immediate is unscaled, post, unprivileged or pre.
 */
static void
fields_immediate(uint32_t major, const unsigned int *imms, size_t nimms,
    unsigned int imm_shift, unsigned int nmodes)
{
	unsigned int size, opc, mode, rt, rn, imm;

	for (size = 0; size < 4; size++)
	for (opc = 0; opc < 4; opc++)
	for (mode = 0; mode < nmodes; mode++)
	for (rt = 0; rt < nitems(field_regs); rt++)
	for (rn = 0; rn < nitems(field_regs); rn++)
	for (imm = 0; imm < nimms; imm++)
		fields_word((size << 30) | (major << 24) | (opc << 22) |
		    (imms[imm] << imm_shift) | (mode << 10) |
		    (field_regs[rn] << 5) | field_regs[rt]);
}

/* The register offset: every option, with and without the shift. */
static void
fields_register_offset(void)
{
	unsigned int size, opc, option, shift, rt, rm;

	for (size = 0; size < 4; size++)
	for (opc = 0; opc < 4; opc++)
	for (option = 0; option < 8; option++)
	for (shift = 0; shift < 2; shift++)
	for (rt = 0; rt < nitems(field_regs); rt++)
	for (rm = 0; rm < nitems(field_regs); rm++)
		fields_word((size << 30) | (0x38U << 24) | (opc << 22) |
		    (1U << 21) | (field_regs[rm] << 16) | (option << 13) |
		    (shift << 12) | (2U << 10) | (3U << 5) | field_regs[rt]);
}

/* Pairs: every opc and type, loads and stores, collisions of registers. */
static void
fields_pairs(void)
{
	unsigned int opc, type, load, imm, rt, rt2, rn;

	for (opc = 0; opc < 4; opc++)
	for (type = 0; type < 4; type++)
	for (load = 0; load < 2; load++)
	for (imm = 0; imm < nitems(field_imm7s); imm++)
	for (rt = 0; rt < nitems(field_regs); rt++)
	for (rt2 = 0; rt2 < nitems(field_regs); rt2++)
	for (rn = 0; rn < nitems(field_regs); rn++)
		fields_word((opc << 30) | (0x14U << 25) | (type << 23) |
		    (load << 22) | (field_imm7s[imm] << 15) |
		    (field_regs[rt2] << 10) | (field_regs[rn] << 5) |
		    field_regs[rt]);
}

/*
 * Every combination of the fields that make the instruction, class by
 * class, with the faulting address at every end of the access: not just
 * what random words happen to hit.
 */
ATF_TC_WITHOUT_HEAD(weird_every_field_combination);
ATF_TC_BODY(weird_every_field_combination, tc)
{

	arena_setup();
	rng_seed(3);
	memset(accepted, 0, sizeof(accepted));
	fields_zva();
	fields_immediate(0x39U, field_imm12s, nitems(field_imm12s), 10, 1);
	fields_immediate(0x38U, field_imm9s, nitems(field_imm9s), 12, 4);
	fields_register_offset();
	fields_pairs();
	check_counts();
}

/*
 * DC ZVA at every block size from nothing to past the arena, every
 * position of the address inside the block and either side of it: the
 * block is zeroed when the size is a power of two of at least eight and
 * the block is in the arena, and in no other case anything changes.
 */
ATF_TC_WITHOUT_HEAD(weird_dczva_every_block_size);
ATF_TC_BODY(weird_dczva_every_block_size, tc)
{
	struct af_regs r;
	uint64_t zva, pos;
	unsigned int rt;

	arena_setup();
	rng_seed(4);
	memset(accepted, 0, sizeof(accepted));
	for (zva = 0; zva <= 2 * ARENA_SIZE + 1; zva++) {
		/* Every size is tried; the positions are few for the big. */
		for (rt = 0; rt < 2; rt++) {
			memset(arena, (int)below(256), ARENA_SIZE);
			regs_random(&r, DC_ZVA_BASE | 3);
			r.x[3] = arena_base + below(ARENA_SIZE);
			pos = r.x[3] - arena_base;
			compare_case(DC_ZVA_BASE | 3, &r, r.x[3], zva, "zva");
			compare_case(DC_ZVA_BASE | 3, &r, (arena_base + pos) ^ 1,
			    zva, "zva far");
		}
	}
	/* The extremes. */
	for (zva = 1; zva != 0; zva <<= 1) {
		memset(arena, (int)below(256), ARENA_SIZE);
		regs_random(&r, DC_ZVA_BASE | 3);
		r.x[3] = arena_base + 64;
		compare_case(DC_ZVA_BASE | 3, &r, r.x[3], zva, "zva power");
		compare_case(DC_ZVA_BASE | 3, &r, r.x[3], zva - 1, "zva below");
		compare_case(DC_ZVA_BASE | 3, &r, r.x[3], zva + 1, "zva above");
	}
	compare_case(DC_ZVA_BASE | 3, &r, r.x[3], UINT64_MAX, "zva max");
	/* The base register is the zero register: a block at address 0. */
	regs_random(&r, DC_ZVA_BASE | REGISTER_ZERO);
	compare_case(DC_ZVA_BASE | REGISTER_ZERO, &r, arena_base,
	    MIN_ZVA_BLOCK, "zva xzr");
	(void)rt;
	ATF_CHECK(accepted[CLASS_ZVA] > 0);
	/* The block sizes that matter, exactly: the limit and the limit + 1. */
	for (zva = MIN_ZVA_BLOCK - 1; zva <= MIN_ZVA_BLOCK + 1; zva++) {
		memset(arena, 0xff, ARENA_SIZE);
		regs_random(&r, DC_ZVA_BASE | 3);
		r.x[3] = arena_base + 64;
		ATF_CHECK_EQ(af_emulate(DC_ZVA_BASE | 3, &r, r.x[3], zva,
		    device_oracle, NULL), zva == MIN_ZVA_BLOCK);
	}
	/* A block of the arena exactly, and one byte more. */
	memset(arena, 0xff, ARENA_SIZE);
	regs_random(&r, DC_ZVA_BASE | 3);
	r.x[3] = arena_base + 100;
	ATF_CHECK_EQ(af_emulate(DC_ZVA_BASE | 3, &r, r.x[3], ARENA_SIZE,
	    device_oracle, NULL), 1);
	ATF_CHECK_EQ(arena[0], 0);
	ATF_CHECK_EQ(arena[ARENA_SIZE - 1], 0);
	ATF_CHECK_EQ(af_emulate(DC_ZVA_BASE | 3, &r, r.x[3], 2 * ARENA_SIZE,
	    device_oracle, NULL), 0);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_random_words);
	ATF_TP_ADD_TC(tp, weird_random_words_of_every_class);
	ATF_TP_ADD_TC(tp, weird_every_field_combination);
	ATF_TP_ADD_TC(tp, weird_dczva_every_block_size);
	return (atf_no_error());
}
