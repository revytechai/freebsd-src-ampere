/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Adversarial tests for the instruction decoder and emulator of the
 * alignment fault fixup.
 *
 * The reference: a second decoder, written here from the encodings of the
 * A64 load/store classes (field by field, bit by bit, with its own names),
 * that says for any 32-bit word whether the fixup must emulate it, what
 * address and how many bytes it touches, and what the registers and the
 * memory must be afterwards.  It works on a copy of the memory and of the
 * registers.  The decoder of the kernel is run on the real ones, and the
 * two are compared: random words, every combination of the fields of every
 * class, every size of DC ZVA block, every position of the faulting
 * address around the access.
 *
 * Seeded and reproducible: the seed is printed, the default is fixed, and
 * ALIGN_FIXUP_TEST_SEED=<number> in the environment replays another.
 */

#include <sys/param.h>
#include <sys/mman.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "align_fixup_subr.h"

#include <atf-c.h>

#define	SEED_ENV		"ALIGN_FIXUP_TEST_SEED"
#define	SEED_DEFAULT		0x9e3779b97f4a7c15ULL
#define	RNG_MULTIPLIER		0x2545f4914f6cdd1dULL
#define	RNG_SHIFT_A		12
#define	RNG_SHIFT_B		25
#define	RNG_SHIFT_C		27
#define	RNG_HIGH_SHIFT		32

#define	PAGE			4096
#define	ARENA_PAGES		2
#define	ARENA_SIZE		(ARENA_PAGES * PAGE)
#define	GUARD_PAGES		1
#define	REGISTER_COUNT		31
#define	REGISTER_ZERO		31
#define	RANDOM_WORDS		1500000
#define	RANDOM_CLASSED		400000
#define	MIN_ACCEPTED_PER_CLASS	100

/* The names of the fields of the encodings, as the reference reads them. */
#define	BIT(w, n)		(((w) >> (n)) & 1U)
#define	BITS(w, hi, lo)		(((w) >> (lo)) & ((1U << ((hi) - (lo) + 1)) - 1U))

enum insn_class {
	CLASS_NONE,		/* not a load/store the fixup emulates */
	CLASS_ZVA,		/* DC ZVA, Xt */
	CLASS_UIMM,		/* register, unsigned immediate */
	CLASS_IMM9,		/* register, 9-bit signed immediate */
	CLASS_REGOFF,		/* register, register offset */
	CLASS_PAIR,		/* register pair */
	CLASS_COUNT
};

/* Which of the classes was accepted, and how often. */
static unsigned long accepted[CLASS_COUNT];
static unsigned long refused[CLASS_COUNT];
static unsigned long prfm_skipped;

static uint64_t rng_state;
static uint64_t seed_used;

static void
rng_seed(uint64_t salt)
{
	const char *s;

	s = getenv(SEED_ENV);
	seed_used = (s != NULL && *s != '\0') ? strtoull(s, NULL, 0) :
	    SEED_DEFAULT;
	if (seed_used == 0)
		seed_used = SEED_DEFAULT;
	rng_state = seed_used + salt * RNG_MULTIPLIER;
	printf("seed: 0x%jx\n", (uintmax_t)seed_used);
}

static uint64_t
rng64(void)
{

	rng_state ^= rng_state >> RNG_SHIFT_A;
	rng_state ^= rng_state << RNG_SHIFT_B;
	rng_state ^= rng_state >> RNG_SHIFT_C;
	return (rng_state * RNG_MULTIPLIER);
}

static uint32_t
rng32(void)
{

	return ((uint32_t)(rng64() >> RNG_HIGH_SHIFT));
}

static uint32_t
below(uint32_t n)
{

	return (rng32() % n);
}

/*
 * The memory the fixup works on: an arena with an unreadable page on each
 * side, so that an access one byte outside of it is a fault, and the
 * answer of "is it Device memory" is yes for the arena and no elsewhere.
 */
static uint8_t *arena;
static uint64_t arena_base;
static uint8_t ref_mem[ARENA_SIZE];
static int device_calls;
/* The access type the oracle must be asked about: -1 any, 0 read, 1 write. */
static int expected_write = -1;
static int wrong_write_flag;

static void
arena_setup(void)
{
	char *map, *start;

	/* The arena is aligned to its own size, so that a block as big as it is can fit. */
	map = mmap(NULL, (ARENA_PAGES + 2 * GUARD_PAGES + ARENA_PAGES) * PAGE,
	    PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
	ATF_REQUIRE(map != MAP_FAILED);
	start = (char *)roundup2((uintptr_t)map + GUARD_PAGES * PAGE,
	    ARENA_SIZE);
	ATF_REQUIRE_EQ(mprotect(start - PAGE, PAGE, PROT_NONE), 0);
	ATF_REQUIRE_EQ(mprotect(start + ARENA_SIZE, PAGE, PROT_NONE), 0);
	arena = (uint8_t *)start;
	arena_base = (uintptr_t)arena;
}

static int
in_arena(uint64_t addr, uint64_t len)
{

	return (len <= ARENA_SIZE && addr >= arena_base &&
	    addr - arena_base <= ARENA_SIZE - len);
}

static int
device_oracle(uint64_t addr, int write, void *arg)
{

	(void)arg;
	device_calls++;
	if (expected_write >= 0 && write != expected_write)
		wrong_write_flag++;
	return (in_arena(addr, 1));
}

/* An oracle that says that all memory is Device: only the rules remain. */
static int
device_everywhere(uint64_t addr, int write, void *arg)
{

	(void)addr;
	(void)write;
	(void)arg;
	return (1);
}

/* An oracle with one page of Normal memory in an address space of Device. */
static uint64_t hole_page;

static int
device_with_hole(uint64_t addr, int write, void *arg)
{

	(void)write;
	(void)arg;
	return (addr < hole_page || addr - hole_page >= PAGE);
}

/* The reference: registers and memory it works on. */
struct state {
	uint64_t	x[REGISTER_COUNT + 1];
	uint64_t	sp;
};

static uint64_t
ref_reg(const struct state *s, unsigned int n, int sp_form)
{

	if (n < REGISTER_ZERO)
		return (s->x[n]);
	return (sp_form ? s->sp : 0);
}

static void
ref_set(struct state *s, unsigned int n, int sp_form, uint64_t v)
{

	if (n < REGISTER_ZERO)
		s->x[n] = v;
	else if (sp_form)
		s->sp = v;
}

static uint64_t
ref_load(uint64_t addr, unsigned int len)
{
	uint64_t v = 0;
	unsigned int i;

	for (i = len; i > 0; i--)
		v = (v << 8) | ref_mem[addr - arena_base + i - 1];
	return (v);
}

static void
ref_store(uint64_t addr, unsigned int len, uint64_t v)
{
	unsigned int i;

	for (i = 0; i < len; i++)
		ref_mem[addr - arena_base + i] = (uint8_t)(v >> (8 * i));
}

/* Sign-extend the low "bits" of v to 64 bits, with arithmetic. */
static uint64_t
ref_sext(uint64_t v, unsigned int bits)
{
	unsigned int up = 64 - bits;

	return ((uint64_t)((int64_t)(v << up) >> up));
}

/* What the reference says about a word. */
struct verdict {
	enum insn_class	cls;
	int		accept;		/* it is emulated */
	int		skip;		/* PRFM: accepted, nothing is done */
	int		writeback_ok;	/* the registers are well defined */
	int		prfm_wb;	/* an unallocated PRFM with writeback */
	int		ldpsw;		/* a sign-extending pair load */
	int		store;		/* the access is a write */
	unsigned int	ldpsw_rt;
	unsigned int	ldpsw_rt2;
	uint64_t	addr;
	uint64_t	len;
};

#define	DC_ZVA_MASK_LOW		0x1fU
#define	DC_ZVA_BASE		0xd50b7420U
#define	MIN_ZVA_BLOCK		8

/*
 * The reference decoder and emulator.  "state" and the memory are
 * modified only when the verdict is "accept".
 */
static void
ref_emulate(uint32_t w, struct state *s, uint64_t far, uint64_t zva,
    struct verdict *v)
{
	unsigned int size, opc, rt, rn, rm, rt2, mode, option, shift, load;
	unsigned int type, pair_opc, n;
	uint64_t base, addr, off, val, val2;
	int64_t imm;
	int wb;

	memset(v, 0, sizeof(*v));
	v->cls = CLASS_NONE;
	v->writeback_ok = 1;

	if ((w & ~DC_ZVA_MASK_LOW) == DC_ZVA_BASE) {
		v->cls = CLASS_ZVA;
		v->store = 1;
		if (zva < MIN_ZVA_BLOCK || (zva & (zva - 1)) != 0)
			return;
		addr = ref_reg(s, BITS(w, 4, 0), 0) & ~(zva - 1);
		v->addr = addr;
		v->len = zva;
		if (!in_arena(addr, zva) || far - addr >= zva)
			return;
		v->accept = 1;
		memset(ref_mem + (addr - arena_base), 0, zva);
		return;
	}

	/* Bits 29:27 of every general register load and store: 111, V = 0. */
	if (BITS(w, 29, 27) == 7 && BIT(w, 26) == 0 && BITS(w, 25, 24) <= 1) {
		size = BITS(w, 31, 30);
		opc = BITS(w, 23, 22);
		rt = BITS(w, 4, 0);
		rn = BITS(w, 9, 5);
		n = 1U << size;
		v->store = opc == 0;
		base = ref_reg(s, rn, 1);
		wb = 0;
		if (BITS(w, 25, 24) == 1) {
			v->cls = CLASS_UIMM;
			addr = base + ((uint64_t)BITS(w, 21, 10) << size);
		} else if (BIT(w, 21) == 0) {
			v->cls = CLASS_IMM9;
			mode = BITS(w, 11, 10);
			imm = (int64_t)ref_sext(BITS(w, 20, 12), 9);
			/* Unprivileged (LDTR, STTR): never emulated. */
			if (mode == 2)
				return;
			addr = mode == 1 ? base : base + imm;
			wb = mode != 0;
		} else if (BITS(w, 11, 10) == 2) {
			v->cls = CLASS_REGOFF;
			option = BITS(w, 15, 13);
			shift = BIT(w, 12);
			rm = BITS(w, 20, 16);
			if (option != 2 && option != 3 && option != 6 &&
			    option != 7)
				return;
			off = ref_reg(s, rm, 0);
			if (option == 2)
				off = (uint32_t)off;
			if (option == 6)
				off = (uint64_t)(int64_t)(int32_t)off;
			addr = base + (off << (shift ? size : 0));
		} else
			return;

		/* The prefetch: size 3, opc 2. */
		if (size == 3 && opc == 2) {
			if (wb) {
				/* Unallocated: pre and post index prefetch. */
				v->prfm_wb = 1;
				return;
			}
			/* Held to the rule of every access: one byte. */
			v->addr = addr;
			v->len = 1;
			if (!in_arena(addr, 1) || far - addr >= 1)
				return;
			v->accept = 1;
			v->skip = 1;
			return;
		}
		/* Unallocated: sign extension to 32 bits of a word or more. */
		if (opc == 3 && size >= 2)
			return;
		v->addr = addr;
		v->len = n;
		if (wb && rt == rn && rn != REGISTER_ZERO)
			v->writeback_ok = 0;
		if (!in_arena(addr, n) || far - addr >= n)
			return;
		v->accept = 1;
		if (opc == 0) {
			val = ref_reg(s, rt, 0);
			ref_store(addr, n, val);
		} else {
			val = ref_load(addr, n);
			if (opc == 2)
				val = ref_sext(val, 8 * n);
			else if (opc == 3)
				val = (uint32_t)ref_sext(val, 8 * n);
			ref_set(s, rt, 0, val);
		}
		if (wb)
			ref_set(s, rn, 1, base + (v->cls == CLASS_IMM9 ?
			    (uint64_t)(int64_t)ref_sext(BITS(w, 20, 12), 9) :
			    0));
		return;
	}

	/* Pairs: bits 29:27 = 101, V = 0, bit 25 = 0. */
	if (BITS(w, 29, 27) == 5 && BIT(w, 26) == 0 && BIT(w, 25) == 0) {
		v->cls = CLASS_PAIR;
		pair_opc = BITS(w, 31, 30);
		type = BITS(w, 24, 23);
		load = BIT(w, 22);
		v->store = !load;
		rt = BITS(w, 4, 0);
		rt2 = BITS(w, 14, 10);
		rn = BITS(w, 9, 5);
		if (pair_opc == 3)
			return;
		/* opc 1 is LDPSW: a load, and not the no-allocate form. */
		if (pair_opc == 1 && (!load || type == 0))
			return;
		n = pair_opc == 2 ? 8 : 4;
		imm = (int64_t)ref_sext(BITS(w, 21, 15), 7) * (int64_t)n;
		base = ref_reg(s, rn, 1);
		addr = type == 1 ? base : base + imm;
		wb = type == 1 || type == 3;
		v->addr = addr;
		v->len = 2 * n;
		if (wb && (rt == rn || rt2 == rn) && rn != REGISTER_ZERO)
			v->writeback_ok = 0;
		if (load && rt == rt2 && rt != REGISTER_ZERO)
			v->writeback_ok = 0;
		if (!in_arena(addr, 2 * n) || far - addr >= 2 * n)
			return;
		v->accept = 1;
		if (load) {
			val = ref_load(addr, n);
			val2 = ref_load(addr + n, n);
			if (pair_opc == 1) {
				v->ldpsw = 1;
				v->ldpsw_rt = rt;
				v->ldpsw_rt2 = rt2;
				val = ref_sext(val, 32);
				val2 = ref_sext(val2, 32);
			}
			ref_set(s, rt, 0, val);
			ref_set(s, rt2, 0, val2);
		} else {
			val = ref_reg(s, rt, 0);
			val2 = ref_reg(s, rt2, 0);
			ref_store(addr, n, val);
			ref_store(addr + n, n, val2);
		}
		if (wb)
			ref_set(s, rn, 1, base + (uint64_t)imm);
		return;
	}
}

/* Register contents for one case. */
static void
regs_random(struct af_regs *r, uint32_t w)
{
	unsigned int i, pick, base_reg;

	for (i = 0; i < REGISTER_COUNT; i++) {
		pick = below(10);
		if (pick < 6)
			r->x[i] = arena_base + ARENA_SIZE / 4 +
			    below(ARENA_SIZE / 2);
		else if (pick < 9)
			r->x[i] = (uint64_t)(int64_t)((int32_t)below(64) - 32);
		else
			r->x[i] = rng64();
	}
	r->x[REGISTER_ZERO] = 0;
	r->sp = arena_base + ARENA_SIZE / 4 + below(ARENA_SIZE / 2);
	/* The base register of the access is in the arena, in the middle. */
	base_reg = BITS(w, 9, 5);
	if (base_reg == REGISTER_ZERO)
		r->sp = arena_base + ARENA_SIZE / 2 + below(512) - 256;
	else
		r->x[base_reg] = arena_base + ARENA_SIZE / 2 + below(512) - 256;
	/* The offset register is a small number, sometimes negative. */
	if (BITS(w, 20, 16) != REGISTER_ZERO && BITS(w, 20, 16) != base_reg)
		r->x[BITS(w, 20, 16)] = (uint64_t)(int64_t)((int32_t)below(128) -
		    64);
}

static void
state_from(const struct af_regs *r, struct state *s)
{

	memcpy(s->x, r->x, sizeof(s->x));
	s->sp = r->sp;
}

/*
 * One case: the word, the registers, the faulting address, the DC ZVA
 * block.  The decoder of the kernel runs on the arena, the reference on its
 * copy; they must agree on whether it is emulated, and when it is, on every
 * register and every byte of memory; when it is not, nothing may have
 * changed.
 */
static void
compare_case(uint32_t w, const struct af_regs *in, uint64_t far, uint64_t zva,
    const char *how)
{
	struct af_regs r;
	struct state s;
	struct verdict v;
	uint8_t before[ARENA_SIZE];
	unsigned int i;
	int got;

	state_from(in, &s);
	memcpy(ref_mem, arena, ARENA_SIZE);
	memcpy(before, arena, ARENA_SIZE);
	r = *in;
	ref_emulate(w, &s, far, zva, &v);
	/* A prefetch with writeback is unallocated: see its own test. */
	if (v.prfm_wb) {
		return;
	}
	expected_write = v.store;
	wrong_write_flag = 0;
	got = af_emulate(w, &r, far, zva, device_oracle, NULL);
	expected_write = -1;
	ATF_REQUIRE_MSG(wrong_write_flag == 0, "%s: insn %08x: the oracle "
	    "was asked about the wrong access type", how, w);
	ATF_REQUIRE_MSG(got == v.accept, "%s seed 0x%jx: insn %08x far "
	    "%jx zva %ju: emulated %d, expected %d", how,
	    (uintmax_t)seed_used, w, (uintmax_t)(far - arena_base),
	    (uintmax_t)zva, got, v.accept);
	if (v.accept)
		accepted[v.cls]++;
	else
		refused[v.cls]++;
	if (v.skip)
		prfm_skipped++;
	if (!v.accept) {
		ATF_REQUIRE_MSG(memcmp(&r, in, sizeof(r)) == 0, "%s: insn "
		    "%08x refused, registers changed", how, w);
		ATF_REQUIRE_MSG(memcmp(arena, before, ARENA_SIZE) == 0,
		    "%s: insn %08x refused, memory changed", how, w);
		return;
	}
	if (!v.writeback_ok)
		return;
	/*
	 * The upper half of the registers of a sign-extending pair load is
	 * judged by weird_ldpsw_sign_extends_to_64_bits alone, so that the
	 * comparison of everything else is not stopped by it.
	 */
	if (v.ldpsw) {
		if (v.ldpsw_rt < REGISTER_COUNT) {
			r.x[v.ldpsw_rt] = (uint32_t)r.x[v.ldpsw_rt];
			s.x[v.ldpsw_rt] = (uint32_t)s.x[v.ldpsw_rt];
		}
		if (v.ldpsw_rt2 < REGISTER_COUNT) {
			r.x[v.ldpsw_rt2] = (uint32_t)r.x[v.ldpsw_rt2];
			s.x[v.ldpsw_rt2] = (uint32_t)s.x[v.ldpsw_rt2];
		}
	}
	for (i = 0; i < REGISTER_COUNT; i++)
		ATF_REQUIRE_MSG(r.x[i] == s.x[i], "%s seed 0x%jx: insn %08x "
		    "x%u is 0x%jx, expected 0x%jx", how, (uintmax_t)seed_used,
		    w, i, (uintmax_t)r.x[i], (uintmax_t)s.x[i]);
	ATF_REQUIRE_MSG(r.sp == s.sp, "%s: insn %08x sp is 0x%jx, expected "
	    "0x%jx", how, w, (uintmax_t)r.sp, (uintmax_t)s.sp);
	ATF_REQUIRE_MSG(memcmp(arena, ref_mem, ARENA_SIZE) == 0, "%s seed "
	    "0x%jx: insn %08x memory differs", how, (uintmax_t)seed_used, w);
}

static const uint64_t zva_blocks[] = { 64, 8, 16, 32, 128, 256, 4096, 0, 4, 12,
    24, 48, 8192, 1 };

static uint64_t
far_for(uint32_t w, const struct af_regs *in, uint64_t zva)
{
	struct state s;
	struct verdict v;
	uint64_t far;

	/* The reference finds where the access is; the fault is somewhere. */
	state_from(in, &s);
	memcpy(ref_mem, arena, ARENA_SIZE);
	ref_emulate(w, &s, 0, zva, &v);
	switch (below(8)) {
	case 0:
		/* A random place in the arena. */
		return (arena_base + below(ARENA_SIZE));
	case 1:
		far = v.addr - 1;
		break;
	case 2:
		far = v.addr + v.len;
		break;
	case 3:
		far = v.addr + v.len - 1;
		break;
	default:
		far = v.addr + (v.len != 0 ? below((uint32_t)v.len) : 0);
		break;
	}
	return (far);
}

/* Words of a class: the bits that make the class, and random the rest. */
static uint32_t
classed_word(unsigned int which)
{
	uint32_t w = rng32();

	switch (which) {
	case 0:	/* unsigned immediate: 111 0 01 */
		w = (w & ~(0x3fU << 24)) | (0x39U << 24);
		if (below(4) != 0)
			w = (w & ~(0xfffU << 10)) | (below(64) << 10);
		break;
	case 1:	/* imm9: 111 0 00, bit 21 = 0 */
		w = (w & ~(0x3fU << 24)) | (0x38U << 24);
		w &= ~(1U << 21);
		break;
	case 2:	/* register offset: 111 0 00, bit 21 = 1, bits 11:10 = 10 */
		w = (w & ~(0x3fU << 24)) | (0x38U << 24);
		w |= 1U << 21;
		w = (w & ~(3U << 10)) | (2U << 10);
		break;
	case 3:	/* pairs: 101 0 0 */
		w = (w & ~(0x1fU << 25)) | (0x14U << 25);
		break;
	default: /* DC ZVA */
		w = DC_ZVA_BASE | (w & DC_ZVA_MASK_LOW);
		break;
	}
	return (w);
}

static void
check_counts(void)
{
	unsigned int c;

	for (c = CLASS_ZVA; c < CLASS_COUNT; c++) {
		printf("class %u: %lu emulated, %lu refused\n", c, accepted[c],
		    refused[c]);
		ATF_CHECK_MSG(accepted[c] >= MIN_ACCEPTED_PER_CLASS,
		    "class %u emulated only %lu times: the test is not "
		    "reaching it", c, accepted[c]);
	}
}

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

/*
 * Every combination of the fields that make the instruction, class by
 * class, with the faulting address at every end of the access: not just
 * what random words happen to hit.
 */
ATF_TC_WITHOUT_HEAD(weird_every_field_combination);
ATF_TC_BODY(weird_every_field_combination, tc)
{
	static const unsigned int regs[] = { 0, 5, 30, 31 };
	static const unsigned int imm12s[] = { 0, 1, 7, 63, 64, 0xfff };
	static const unsigned int imm9s[] = { 0, 1, 0x7f, 0x80, 0xff, 0x100,
	    0x1ff };
	static const unsigned int imm7s[] = { 0, 1, 0x3f, 0x40, 0x41, 0x7f };
	struct af_regs r;
	uint32_t w;
	unsigned int size, opc, mode, option, s, rt, rn, rm, rt2, imm, type;
	unsigned int l, k;

	arena_setup();
	rng_seed(3);
	memset(accepted, 0, sizeof(accepted));
#define	GO(word)	do {						\
	w = (word);							\
	for (k = 0; k < 3; k++) {					\
		memset(arena, (int)below(256), ARENA_SIZE);		\
		regs_random(&r, w);					\
		compare_case(w, &r, far_for(w, &r, 0), 0, "fields");	\
	}								\
} while (0)
	/* DC ZVA: every register, every block size, the fault at each end. */
	for (rt = 0; rt < nitems(regs); rt++)
	for (imm = 0; imm < nitems(zva_blocks); imm++)
	for (k = 0; k < 8; k++) {
		w = DC_ZVA_BASE | regs[rt];
		memset(arena, (int)below(256), ARENA_SIZE);
		regs_random(&r, w);
		r.x[regs[rt] == REGISTER_ZERO ? 0 : regs[rt]] = arena_base +
		    below(ARENA_SIZE);
		compare_case(w, &r, far_for(w, &r, zva_blocks[imm]),
		    zva_blocks[imm], "fields zva");
	}
	/* Unsigned immediate. */
	for (size = 0; size < 4; size++)
	for (opc = 0; opc < 4; opc++)
	for (rt = 0; rt < nitems(regs); rt++)
	for (rn = 0; rn < nitems(regs); rn++)
	for (imm = 0; imm < nitems(imm12s); imm++)
		GO((size << 30) | (0x39U << 24) | (opc << 22) |
		    (imm12s[imm] << 10) | (regs[rn] << 5) | regs[rt]);
	/* The 9-bit immediate: unscaled, post, unprivileged, pre. */
	for (size = 0; size < 4; size++)
	for (opc = 0; opc < 4; opc++)
	for (mode = 0; mode < 4; mode++)
	for (rt = 0; rt < nitems(regs); rt++)
	for (rn = 0; rn < nitems(regs); rn++)
	for (imm = 0; imm < nitems(imm9s); imm++)
		GO((size << 30) | (0x38U << 24) | (opc << 22) |
		    (imm9s[imm] << 12) | (mode << 10) | (regs[rn] << 5) |
		    regs[rt]);
	/* The register offset: every option, with and without the shift. */
	for (size = 0; size < 4; size++)
	for (opc = 0; opc < 4; opc++)
	for (option = 0; option < 8; option++)
	for (s = 0; s < 2; s++)
	for (rt = 0; rt < nitems(regs); rt++)
	for (rm = 0; rm < nitems(regs); rm++)
		GO((size << 30) | (0x38U << 24) | (opc << 22) | (1U << 21) |
		    (regs[rm] << 16) | (option << 13) | (s << 12) |
		    (2U << 10) | (3U << 5) | regs[rt]);
	/* Pairs: every opc and type, loads and stores, collisions of registers. */
	for (opc = 0; opc < 4; opc++)
	for (type = 0; type < 4; type++)
	for (l = 0; l < 2; l++)
	for (imm = 0; imm < nitems(imm7s); imm++)
	for (rt = 0; rt < nitems(regs); rt++)
	for (rt2 = 0; rt2 < nitems(regs); rt2++)
	for (rn = 0; rn < nitems(regs); rn++)
		GO((opc << 30) | (0x14U << 25) | (type << 23) | (l << 22) |
		    (imm7s[imm] << 15) | (regs[rt2] << 10) | (regs[rn] << 5) |
		    regs[rt]);
#undef GO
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

/*
 * The target check, at every edge: the access in the arena exactly, one
 * byte before it, one byte after it; the faulting address at either end of
 * the access and one byte outside; lengths of every size; and an access
 * that wraps around the end of the address space.
 */
ATF_TC_WITHOUT_HEAD(weird_target_every_edge);
ATF_TC_BODY(weird_target_every_edge, tc)
{
	static const uint64_t lens[] = { 1, 2, 4, 8, 16, 64, PAGE, PAGE + 1,
	    2 * PAGE, ARENA_SIZE };
	uint64_t starts[4], addr, len, fars[4];
	unsigned int l, a, f;
	int want;

	arena_setup();
	for (l = 0; l < nitems(lens); l++) {
		len = lens[l];
		starts[0] = arena_base - 1;
		starts[1] = arena_base;
		starts[2] = arena_base + ARENA_SIZE - len;
		starts[3] = arena_base + ARENA_SIZE - len + 1;
		for (a = 0; a < nitems(starts); a++) {
			addr = starts[a];
			fars[0] = addr - 1;
			fars[1] = addr;
			fars[2] = addr + len - 1;
			fars[3] = addr + len;
			for (f = 0; f < nitems(fars); f++) {
				want = in_arena(addr, len) && fars[f] >= addr &&
				    fars[f] - addr < len;
				ATF_CHECK_MSG(af_target_ok(addr, len, fars[f],
				    0, device_oracle, NULL) == want, "len "
				    "%ju start %u far %u", (uintmax_t)len, a,
				    f);
			}
		}
	}
	/* Wrapping: the last byte is before the first. */
	ATF_CHECK(!af_target_ok(UINT64_MAX, 2, UINT64_MAX, 0, device_oracle,
	    NULL));
	ATF_CHECK(!af_target_ok(UINT64_MAX - 3, 8, UINT64_MAX - 3, 0,
	    device_oracle, NULL));
	ATF_CHECK(!af_target_ok(arena_base, UINT64_MAX, arena_base, 0,
	    device_oracle, NULL));
	/* A length of nothing contains no faulting address. */
	ATF_CHECK(!af_target_ok(arena_base, 0, arena_base, 0, device_oracle,
	    NULL));
	/* The same where everything is Device: the rules stand on their own. */
	ATF_CHECK(!af_target_ok(UINT64_MAX, 2, UINT64_MAX, 0,
	    device_everywhere, NULL));
	ATF_CHECK(!af_target_ok(UINT64_MAX - 3, 8, UINT64_MAX - 3, 0,
	    device_everywhere, NULL));
	ATF_CHECK(!af_target_ok(0x1000, UINT64_MAX, 0x1000, 0,
	    device_everywhere, NULL));
	ATF_CHECK(af_target_ok(UINT64_MAX - 7, 8, UINT64_MAX, 0,
	    device_everywhere, NULL));
	ATF_CHECK(!af_target_ok(0x1000, 8, 0x1008, 0, device_everywhere,
	    NULL));
	ATF_CHECK(af_target_ok(0x1000, 8, 0x1007, 0, device_everywhere, NULL));
}

/*
 * A page of Normal memory anywhere inside an access, or at either end of
 * it, refuses the access: for every length from a few bytes to several
 * pages, every start inside a page, every page of the span as the hole.
 */
ATF_TC_WITHOUT_HEAD(weird_target_every_page_hole);
ATF_TC_BODY(weird_target_every_page_hole, tc)
{
	static const uint64_t starts[] = { 0, 1, 7, 8, PAGE - 8, PAGE - 1 };
	static const uint64_t lens[] = { 1, 8, 9, PAGE, PAGE + 1, 2 * PAGE,
	    2 * PAGE + 9, 4 * PAGE, 5 * PAGE + 1 };
	const uint64_t span = 0x40000000ULL;
	uint64_t addr, len, last, far;
	unsigned int s, l, h;
	int want;

	for (s = 0; s < nitems(starts); s++)
	for (l = 0; l < nitems(lens); l++)
	for (h = 0; h < 8; h++) {
		addr = span + starts[s];
		len = lens[l];
		last = addr + len - 1;
		hole_page = span + h * PAGE;
		/* The fault is at the first byte, the last, or in between. */
		for (far = addr; far <= last; far += len > 1 ? len - 1 : 1) {
			/* The hole is in the access when it holds a byte of it. */
			want = !(hole_page + PAGE > addr && hole_page <= last);
			ATF_CHECK_MSG(af_target_ok(addr, len, far, 0,
			    device_with_hole, NULL) == want, "start +%ju len "
			    "%ju hole page %u", (uintmax_t)starts[s],
			    (uintmax_t)len, h);
			if (len == 1)
				break;
		}
	}
}

/* The piecewise memory access against a byte array, at every alignment. */
ATF_TC_WITHOUT_HEAD(weird_piecewise_access_every_alignment);
ATF_TC_BODY(weird_piecewise_access_every_alignment, tc)
{
	uint8_t shadow[ARENA_SIZE];
	uint64_t v, got;
	unsigned int n, off, i, t, k;
	uint64_t a;

	arena_setup();
	rng_seed(5);
	for (t = 0; t < 2000; t++)
	for (n = 1; n <= 8; n++)
	for (off = 0; off < 16; off++) {
		for (i = 0; i < ARENA_SIZE; i++)
			arena[i] = shadow[i] = (uint8_t)rng32();
		v = rng64();
		a = arena_base + 64 + off;
		mem_write(a, n, v);
		for (k = 0; k < n; k++)
			shadow[64 + off + k] = (uint8_t)(v >> (8 * k));
		ATF_REQUIRE_MSG(memcmp(arena, shadow, ARENA_SIZE) == 0,
		    "write %u at +%u: not exactly the bytes asked", n, off);
		got = mem_read(a, n);
		ATF_REQUIRE_MSG(got == (n == 8 ? v : v & ((1ULL << (8 * n)) - 1)),
		    "read %u at +%u", n, off);
	}
}

/* Sign extension and register extension against arithmetic. */
ATF_TC_WITHOUT_HEAD(weird_extension_arithmetic);
ATF_TC_BODY(weird_extension_arithmetic, tc)
{
	static const unsigned int amounts[] = { 0, 1, 2, 3 };
	uint64_t v, want;
	unsigned int bits, opt, i, k;

	rng_seed(6);
	for (i = 0; i < 20000; i++) {
		v = rng64();
		bits = 1 + below(64);
		ATF_CHECK_EQ(sext(v, bits), ref_sext(v, bits));
		for (opt = 0; opt < 16; opt++)
			for (k = 0; k < nitems(amounts); k++) {
				switch (opt) {
				case 2:
					want = (uint64_t)(uint32_t)v;
					break;
				case 3:
				case 7:
					want = v;
					break;
				case 6:
					want = (uint64_t)(int64_t)(int32_t)v;
					break;
				default:
					want = 0;
					break;
				}
				if (opt == 2 || opt == 3 || opt == 6 ||
				    opt == 7)
					want <<= amounts[k];
				ATF_CHECK_EQ(extend_reg(v, opt, amounts[k]), want);
			}
	}
	/* The edges of sext: one bit, and all the bits. */
	ATF_CHECK_EQ(sext(1, 1), UINT64_MAX);
	ATF_CHECK_EQ(sext(0, 1), 0);
	ATF_CHECK_EQ(sext(UINT64_MAX, 64), UINT64_MAX);
	ATF_CHECK_EQ(sext(1ULL << 63, 64), 1ULL << 63);
}

/*
 * The attribute the MMU reports for the address: the attribute byte of
 * the memory, as MAIR_EL1 holds it (the encoding, not an index).  Only the
 * byte counts, and of all 256 values those whose upper nibble is 0000 are
 * Device, of any kind; no Normal attribute is.
 */
ATF_TC_WITHOUT_HEAD(weird_attribute_bytes);
ATF_TC_BODY(weird_attribute_bytes, tc)
{
	static const unsigned int normal[] = { 0x44, 0xbb, 0xf0, 0xff, 0x4f,
	    0x10, 0x80 };
	uint64_t a;
	unsigned int v, hi;

	for (v = 0; v < 256; v++)
		for (hi = 0; hi < 3; hi++) {
			a = ((uint64_t)hi << 8) | v;
			a |= (uint64_t)hi << 56;
			ATF_CHECK_MSG(af_attr_is_device(a) == ((v & 0xf0) == 0),
			    "attribute 0x%jx", (uintmax_t)a);
		}
	for (v = 0; v < nitems(normal); v++)
		ATF_CHECK(!af_attr_is_device(normal[v]));
	/* Device-nGRE and Device-GRE are Device, as the Device ones are. */
	ATF_CHECK(af_attr_is_device(0x08));
	ATF_CHECK(af_attr_is_device(0x0c));
}

/* The rules of the glue at their edges. */
ATF_TC_WITHOUT_HEAD(weird_glue_edges);
ATF_TC_BODY(weird_glue_edges, tc)
{
	static const uint64_t kernel_start = 0xffff000000000000ULL;
	struct af_fault f, before;
	uint64_t elr;
	unsigned int i;

	/* The program counter: one byte before the kernel, at it, after it. */
	ATF_CHECK(!af_kern_pc_ok(kernel_start - 1, kernel_start));
	ATF_CHECK(!af_kern_pc_ok(kernel_start - 4, kernel_start));
	ATF_CHECK(af_kern_pc_ok(kernel_start, kernel_start));
	ATF_CHECK(!af_kern_pc_ok(kernel_start + 1, kernel_start));
	ATF_CHECK(!af_kern_pc_ok(kernel_start + 2, kernel_start));
	ATF_CHECK(!af_kern_pc_ok(kernel_start + 3, kernel_start));
	ATF_CHECK(af_kern_pc_ok(kernel_start + 4, kernel_start));
	ATF_CHECK(af_kern_pc_ok(UINT64_MAX - 3, kernel_start));
	ATF_CHECK(!af_kern_pc_ok(UINT64_MAX, kernel_start));
	ATF_CHECK(!af_kern_pc_ok(0, kernel_start));
	/* A kernel that starts at zero: everything aligned is the kernel. */
	ATF_CHECK(af_kern_pc_ok(0, 0));
	ATF_CHECK(!af_kern_pc_ok(2, 0));
	/* The step wraps around the address space and stays four bytes. */
	elr = UINT64_MAX - 3;
	af_fixup_step(&elr);
	ATF_CHECK_EQ(elr, 0);

	/* A refused fault changes nothing, whatever the registers are. */
	arena_setup();
	memset(&f, 0, sizeof(f));
	for (i = 0; i < 31; i++)
		f.x[i] = 0x1111111100000000ULL + i;
	f.sp = 0x2222;
	f.elr = kernel_start + 8;
	f.far = arena_base;
	before = f;
	/* LDXR X0, [X1]: an exclusive is never emulated. */
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xc85f7c20, 64, device_oracle, NULL),
	    0);
	ATF_CHECK(memcmp(&f, &before, sizeof(f)) == 0);
	/* An accepted one steps the program counter by four, no more. */
	memset(arena, 0x5a, ARENA_SIZE);
	f.x[1] = arena_base + 8;
	f.far = arena_base + 8;
	before = f;
	/* LDR X0, [X1] */
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xf9400020, 64, device_oracle, NULL),
	    1);
	ATF_CHECK_EQ(f.elr, before.elr + 4);
	ATF_CHECK_EQ(f.x[0], 0x5a5a5a5a5a5a5a5aULL);
	for (i = 1; i < 31; i++)
		ATF_CHECK_EQ(f.x[i], before.x[i]);
	ATF_CHECK_EQ(f.sp, before.sp);

	/* The link register is a register: LDR X30, [X1] loads it. */
	memset(arena, 0x77, ARENA_SIZE);
	f.far = f.x[1] = arena_base + 16;
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xf940003e, 64, device_oracle, NULL),
	    1);
	ATF_CHECK_EQ(f.x[30], 0x7777777777777777ULL);
	/*
	 * The stack pointer is written back by a pre-index access through it:
	 * STP X29, X30, [SP, #-16]!, the first instruction of a function.
	 */
	f.x[29] = 0x2929292929292929ULL;
	f.x[30] = 0x3030303030303030ULL;
	f.sp = arena_base + 64;
	f.far = arena_base + 48;
	f.elr = kernel_start + 8;
	ATF_CHECK_EQ(af_fixup_fault(&f, 0xa9bf7bfd, 64, device_oracle, NULL),
	    1);
	ATF_CHECK_EQ(f.sp, arena_base + 48);
	ATF_CHECK_EQ(f.elr, kernel_start + 12);
	ATF_CHECK_EQ(mem_read(arena_base + 48, 8), 0x2929292929292929ULL);
	ATF_CHECK_EQ(mem_read(arena_base + 56, 8), 0x3030303030303030ULL);
	ATF_CHECK_EQ(f.x[29], 0x2929292929292929ULL);
	ATF_CHECK_EQ(f.x[30], 0x3030303030303030ULL);
}

/*
 * A prefetch with a pre or post index is not an instruction: the encoding
 * is unallocated, and the fixup does not emulate it, or write back the
 * base register.
 */
ATF_TC_WITHOUT_HEAD(weird_prefetch_with_writeback_is_unallocated);
ATF_TC_BODY(weird_prefetch_with_writeback_is_unallocated, tc)
{
	struct af_regs r, before;
	unsigned int mode;

	arena_setup();
	for (mode = 1; mode < 4; mode += 2) {
		memset(&r, 0, sizeof(r));
		r.x[1] = arena_base + 64;
		before = r;
		/* PRFM-class: size 3, opc 2, imm9 form with this mode. */
		ATF_CHECK_EQ(af_emulate(0xf8800020U | (mode << 10), &r,
		    arena_base + 64, 64, device_oracle, NULL), 0);
		ATF_CHECK(memcmp(&r, &before, sizeof(r)) == 0);
	}
}

/*
 * A prefetch cannot fault with an alignment fault: a fixup that is asked
 * about one whose address is not the faulting address is asked about
 * something that did not happen, and refuses it like every other access.
 */
ATF_TC_WITHOUT_HEAD(weird_prefetch_is_held_to_the_fault_address);
ATF_TC_BODY(weird_prefetch_is_held_to_the_fault_address, tc)
{
	struct af_regs r;

	arena_setup();
	memset(&r, 0, sizeof(r));
	r.x[1] = arena_base + 64;
	/* PRFM PLDL1KEEP, [X1]: the fault address is elsewhere. */
	ATF_CHECK_EQ(af_emulate(0xf9800020U, &r, arena_base + 512, 64,
	    device_oracle, NULL), 0);
}

/*
 * LDPSW sign-extends each 32-bit word to 64 bits: a word of 0x80000000
 * is 0xffffffff80000000 in the X register (checked on the hardware).
 */
ATF_TC_WITHOUT_HEAD(weird_ldpsw_sign_extends_to_64_bits);
ATF_TC_BODY(weird_ldpsw_sign_extends_to_64_bits, tc)
{
	struct af_regs r;

	arena_setup();
	memset(arena, 0, ARENA_SIZE);
	mem_write(arena_base + 8, 4, 0x80000000U);
	mem_write(arena_base + 12, 4, 0x00000001U);
	memset(&r, 0, sizeof(r));
	r.x[2] = arena_base + 8;
	/* LDPSW X0, X1, [X2, #0] */
	ATF_CHECK_EQ(af_emulate(0x69400440, &r, arena_base + 8, 64,
	    device_oracle, NULL), 1);
	ATF_CHECK_EQ(r.x[0], 0xffffffff80000000ULL);
	ATF_CHECK_EQ(r.x[1], 0x0000000000000001ULL);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_random_words);
	ATF_TP_ADD_TC(tp, weird_random_words_of_every_class);
	ATF_TP_ADD_TC(tp, weird_every_field_combination);
	ATF_TP_ADD_TC(tp, weird_dczva_every_block_size);
	ATF_TP_ADD_TC(tp, weird_target_every_edge);
	ATF_TP_ADD_TC(tp, weird_target_every_page_hole);
	ATF_TP_ADD_TC(tp, weird_piecewise_access_every_alignment);
	ATF_TP_ADD_TC(tp, weird_extension_arithmetic);
	ATF_TP_ADD_TC(tp, weird_attribute_bytes);
	ATF_TP_ADD_TC(tp, weird_glue_edges);
	ATF_TP_ADD_TC(tp, weird_ldpsw_sign_extends_to_64_bits);
	ATF_TP_ADD_TC(tp, weird_prefetch_with_writeback_is_unallocated);
	ATF_TP_ADD_TC(tp, weird_prefetch_is_held_to_the_fault_address);

	return (atf_no_error());
}
