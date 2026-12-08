/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The reference that the emulator of the alignment fault fixup is held to in
 * the weird tests: the verdict that a word must get, and the models of the
 * access, of the DC ZVA block and of the extension.
 */

#ifndef	_WEIRD_FIXUP_VERDICT_H_
#define	_WEIRD_FIXUP_VERDICT_H_

#include "weird_fixup_single.h"

/* DC ZVA: a whole block, aligned down, and the fault address inside it. */
static __inline void
ref_zva(uint32_t w, struct state *s, uint64_t far, uint64_t zva,
    struct verdict *v)
{
	uint64_t addr;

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
}

/* The effect of an accepted pair load or store. */
static __inline void
ref_pair_effect(uint32_t w, struct state *s, uint64_t addr, unsigned int n,
    struct verdict *v)
{
	unsigned int rt, rt2;
	uint64_t val, val2;

	rt = BITS(w, 4, 0);
	rt2 = BITS(w, 14, 10);
	if (BIT(w, 22) == 0) {
		val = ref_reg(s, rt, 0);
		val2 = ref_reg(s, rt2, 0);
		ref_store(addr, n, val);
		ref_store(addr + n, n, val2);
		return;
	}
	val = ref_load(addr, n);
	val2 = ref_load(addr + n, n);
	if (BITS(w, 31, 30) == 1) {
		v->ldpsw = 1;
		v->ldpsw_rt = rt;
		v->ldpsw_rt2 = rt2;
		val = ref_sext(val, 32);
		val2 = ref_sext(val2, 32);
	}
	ref_set(s, rt, 0, val);
	ref_set(s, rt2, 0, val2);
}

/* A pair whose load or write back the EL1 return would drop. */
static __inline int
ref_pair_kept(int load, int wb, unsigned int rt, unsigned int rt2,
    unsigned int rn)
{

	return ((load && (ref_kept(rt) || ref_kept(rt2))) ||
	    (wb && ref_kept(rn)));
}

/* A pair that has no meaning: opc 3, or LDPSW as a store or no-allocate. */
static __inline int
ref_pair_unallocated(unsigned int pair_opc, unsigned int type, int load)
{

	return (pair_opc == 3 || (pair_opc == 1 && (!load || type == 0)));
}

/* Pairs: bits 29:27 = 101, V = 0, bit 25 = 0. */
static __inline void
ref_pair(uint32_t w, struct state *s, uint64_t far, struct verdict *v)
{
	unsigned int pair_opc, type, load, rt, rt2, rn, n;
	uint64_t base, addr;
	int64_t imm;
	int wb;

	v->cls = CLASS_PAIR;
	pair_opc = BITS(w, 31, 30);
	type = BITS(w, 24, 23);
	load = BIT(w, 22);
	v->store = !load;
	rt = BITS(w, 4, 0);
	rt2 = BITS(w, 14, 10);
	rn = BITS(w, 9, 5);
	if (ref_pair_unallocated(pair_opc, type, load))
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
	if (ref_pair_kept(load, wb, rt, rt2, rn))
		return;
	if (!in_arena(addr, 2 * n) || far - addr >= 2 * n)
		return;
	v->accept = 1;
	ref_pair_effect(w, s, addr, n, v);
	if (wb)
		ref_set(s, rn, 1, base + (uint64_t)imm);
}

/*
 * The reference decoder and emulator. "state" and the memory are modified only
 * when the verdict is "accept".
 */
static __inline void
ref_emulate(uint32_t w, struct state *s, uint64_t far, uint64_t zva,
    struct verdict *v)
{

	memset(v, 0, sizeof(*v));
	v->cls = CLASS_NONE;
	v->writeback_ok = 1;
	if ((w & ~DC_ZVA_MASK_LOW) == DC_ZVA_BASE)
		ref_zva(w, s, far, zva, v);
	else if (BITS(w, 29, 27) == 7 && BIT(w, 26) == 0 &&
	    BITS(w, 25, 24) <= 1)
		ref_single(w, s, far, v);
	else if (BITS(w, 29, 27) == 5 && BIT(w, 26) == 0 && BIT(w, 25) == 0)
		ref_pair(w, s, far, v);
}

/* Register contents for one case. */
static __inline void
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

static __inline void
state_from(const struct af_regs *r, struct state *s)
{

	memcpy(s->x, r->x, sizeof(s->x));
	s->sp = r->sp;
}

/*
 * One case: the word, the registers, the faulting address, the DC ZVA block.
 * The decoder of the kernel runs on the arena, the reference on its copy.
 */
static __inline void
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

static __inline uint64_t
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
static __inline uint32_t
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

static __inline void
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

#endif	/* _WEIRD_FIXUP_VERDICT_H_ */
