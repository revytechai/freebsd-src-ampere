/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The reference emulator of the single loads and stores for the weird tests
 * of the alignment fault fixup: the address of the register offset forms,
 * the prefetch, and the effect of an accepted access.
 */

#ifndef	_WEIRD_FIXUP_SINGLE_H_
#define	_WEIRD_FIXUP_SINGLE_H_

#include "weird_fixup_common.h"

/* The register offset of a register-offset form, extended as asked. */
static __inline int
ref_regoff_addr(uint32_t w, struct state *s, uint64_t base,
    unsigned int size, uint64_t *addr)
{
	unsigned int option, shift;
	uint64_t off;

	option = BITS(w, 15, 13);
	shift = BIT(w, 12);
	if (option != 2 && option != 3 && option != 6 && option != 7)
		return (0);
	off = ref_reg(s, BITS(w, 20, 16), 0);
	if (option == 2)
		off = (uint32_t)off;
	if (option == 6)
		off = (uint64_t)(int64_t)(int32_t)off;
	*addr = base + (off << (shift ? size : 0));
	return (1);
}

/* The address of a single load or store, and whether it writes back. */
static __inline int
ref_single_addr(uint32_t w, struct state *s, struct verdict *v,
    uint64_t *addr, int *wb)
{
	unsigned int size, mode;
	uint64_t base;
	int64_t imm;

	size = BITS(w, 31, 30);
	base = ref_reg(s, BITS(w, 9, 5), 1);
	*wb = 0;
	if (BITS(w, 25, 24) == 1) {
		v->cls = CLASS_UIMM;
		*addr = base + ((uint64_t)BITS(w, 21, 10) << size);
		return (1);
	}
	if (BIT(w, 21) == 0) {
		v->cls = CLASS_IMM9;
		mode = BITS(w, 11, 10);
		imm = (int64_t)ref_sext(BITS(w, 20, 12), 9);
		/* Unprivileged (LDTR, STTR): never emulated. */
		if (mode == 2)
			return (0);
		*addr = mode == 1 ? base : base + imm;
		*wb = mode != 0;
		return (1);
	}
	if (BITS(w, 11, 10) == 2) {
		v->cls = CLASS_REGOFF;
		return (ref_regoff_addr(w, s, base, size, addr));
	}
	return (0);
}

/* The prefetch, size 3 opc 2: held to the rule of every access. */
static __inline void
ref_prefetch(uint64_t addr, uint64_t far, int wb, struct verdict *v)
{

	/* Unallocated: pre and post index prefetch. */
	if (wb) {
		v->prfm_wb = 1;
		return;
	}
	v->addr = addr;
	v->len = 1;
	if (!in_arena(addr, 1) || far - addr >= 1)
		return;
	v->accept = 1;
	v->skip = 1;
}

/* The effect of an accepted single load or store. */
static __inline void
ref_single_effect(uint32_t w, struct state *s, uint64_t addr, uint64_t base,
    int wb, const struct verdict *v)
{
	unsigned int opc, rt, rn, n;
	uint64_t val;

	opc = BITS(w, 23, 22);
	rt = BITS(w, 4, 0);
	rn = BITS(w, 9, 5);
	n = 1U << BITS(w, 31, 30);
	if (opc == 0) {
		ref_store(addr, n, ref_reg(s, rt, 0));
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
		    (uint64_t)(int64_t)ref_sext(BITS(w, 20, 12), 9) : 0));
}

/* The general register loads and stores: bits 29:27 are 111, V = 0. */
static __inline void
ref_single(uint32_t w, struct state *s, uint64_t far, struct verdict *v)
{
	unsigned int size, opc, rt, rn, n;
	uint64_t addr, base;
	int wb;

	size = BITS(w, 31, 30);
	opc = BITS(w, 23, 22);
	rt = BITS(w, 4, 0);
	rn = BITS(w, 9, 5);
	n = 1U << size;
	v->store = opc == 0;
	base = ref_reg(s, rn, 1);
	if (!ref_single_addr(w, s, v, &addr, &wb))
		return;
	if (size == 3 && opc == 2) {
		ref_prefetch(addr, far, wb, v);
		return;
	}
	/* Unallocated: sign extension to 32 bits of a word or more. */
	if (opc == 3 && size >= 2)
		return;
	v->addr = addr;
	v->len = n;
	if (wb && rt == rn && rn != REGISTER_ZERO)
		v->writeback_ok = 0;
	if ((opc != 0 && ref_kept(rt)) || (wb && ref_kept(rn)))
		return;
	if (!in_arena(addr, n) || far - addr >= n)
		return;
	v->accept = 1;
	ref_single_effect(w, s, addr, base, wb, v);
}

#endif	/* _WEIRD_FIXUP_SINGLE_H_ */
