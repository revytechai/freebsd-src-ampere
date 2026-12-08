/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the weird tests of the alignment fault fixup share: the random
 * generator, the arena that stands for Device memory, the reference decoder
 * and the verdict that the emulator is held to.
 */

#ifndef	_WEIRD_FIXUP_COMMON_H_
#define	_WEIRD_FIXUP_COMMON_H_

#include <sys/mman.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <atf-c.h>

#include "align_fixup_emul.h"
#include "weird_common.h"

/* The random generator is the one of the other weird tests. */
#define	rng_seed(salt)	weird_seed(salt)
#define	rng64()		weird_next()
#define	rng32()		weird_u32()
#define	below(n)	weird_below(n)
#define	seed_used	weird_seed_used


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

static __inline void
arena_setup(void)
{
	char *map, *start;

	/* The arena is aligned to its own size: a block as big as it fits. */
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

static __inline int
in_arena(uint64_t addr, uint64_t len)
{

	return (len <= ARENA_SIZE && addr >= arena_base &&
	    addr - arena_base <= ARENA_SIZE - len);
}

static __inline int
device_oracle(uint64_t addr, int write, void *arg)
{

	(void)arg;
	device_calls++;
	if (expected_write >= 0 && write != expected_write)
		wrong_write_flag++;
	return (in_arena(addr, 1));
}

/* An oracle that says that all memory is Device: only the rules remain. */
static __inline int
device_everywhere(uint64_t addr, int write, void *arg)
{

	(void)addr;
	(void)write;
	(void)arg;
	return (1);
}

/* An oracle with one page of Normal memory in an address space of Device. */
static uint64_t hole_page;

static __inline int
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

static __inline uint64_t
ref_reg(const struct state *s, unsigned int n, int sp_form)
{

	if (n < REGISTER_ZERO)
		return (s->x[n]);
	return (sp_form ? s->sp : 0);
}

static __inline void
ref_set(struct state *s, unsigned int n, int sp_form, uint64_t v)
{

	if (n < REGISTER_ZERO)
		s->x[n] = v;
	else if (sp_form)
		s->sp = v;
}

static __inline uint64_t
ref_load(uint64_t addr, unsigned int len)
{
	uint64_t v = 0;
	unsigned int i;

	for (i = len; i > 0; i--)
		v = (v << 8) | ref_mem[addr - arena_base + i - 1];
	return (v);
}

static __inline void
ref_store(uint64_t addr, unsigned int len, uint64_t v)
{
	unsigned int i;

	for (i = 0; i < len; i++)
		ref_mem[addr - arena_base + i] = (uint8_t)(v >> (8 * i));
}

/* Sign-extend the low "bits" of v to 64 bits, with arithmetic. */
static __inline uint64_t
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

/* x18 to x28: the EL1 exception return does not reload them. */
#define	REF_KEPT_FIRST	18
#define	REF_KEPT_LAST	28

static __inline int
ref_kept(unsigned int reg)
{

	return (reg >= REF_KEPT_FIRST && reg <= REF_KEPT_LAST);
}

#endif	/* _WEIRD_FIXUP_COMMON_H_ */
