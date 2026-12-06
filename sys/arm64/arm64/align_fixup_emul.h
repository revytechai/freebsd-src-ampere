/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The emulator half of the arm64 kernel alignment-fault fixup: the register
 * file, the instruction decoder and emulator (af_emulate), and the rules of
 * the production path.  They touch only the addresses and the register file
 * they are given, and ask the caller whether an address is Device memory, so
 * they can be tested from userland.
 */

#ifndef	_ARM64_ALIGN_FIXUP_EMUL_H_
#define	_ARM64_ALIGN_FIXUP_EMUL_H_

#include "align_fixup_insn.h"

/*
 * The register file the emulator works on.  x[AF_REG_LR] is the link
 * register and x[AF_REG_ZR] always reads as zero (XZR); "sp" is the stack
 * pointer.
 */
struct af_regs {
	uint64_t	x[AF_NREG + 1];
	uint64_t	sp;
};

/*
 * The rules of the production path of the fixup, so that they can be
 * tested from userland.
 */

/*
 * May the fixup step over the instruction at elr?  It must be an
 * instruction of the kernel: the fixup emulates the accesses of the
 * kernel, and a program that takes an alignment fault on Device memory
 * gets the SIGBUS it would get without the fixup.  It must also be
 * aligned on four bytes, as every A64 instruction is.
 */
static __inline int
af_kern_pc_ok(uint64_t elr, uint64_t kernel_start)
{

	return (elr >= kernel_start && (elr & 3) == 0);
}

/*
 * The fixup is done: the instruction that faulted is stepped over, so
 * that the kernel does not take the same fault again.
 */
static __inline void
af_fixup_step(uint64_t *elr)
{

	*elr += 4;
}

/* Is the memory at addr Device memory?  "write" selects the access type. */
typedef int (*af_isdev_t)(uint64_t addr, int write, void *arg);

static __inline uint64_t
af_getreg(const struct af_regs *r, u_int n, int use_sp)
{
	if (n < AF_NREG)
		return (r->x[n]);
	return (use_sp ? r->sp : 0);
}

static __inline void
af_setreg(struct af_regs *r, u_int n, int use_sp, uint64_t v)
{
	if (n < AF_NREG)
		r->x[n] = v;
	else if (use_sp)
		r->sp = v;
}

/*
 * Is the faulting address inside the access we decoded, and is every page
 * the access touches Device memory?  The first and last byte and each page
 * boundary in between are asked, so an access that runs off the end of a
 * Device mapping is refused.  An emulation that fails a check is refused
 * before anything is touched, so the caller panics as it would without the
 * fixup.
 */
static __inline int
af_target_ok(uint64_t addr, uint64_t len, uint64_t far, int write,
    af_isdev_t isdev, void *arg)
{
	uint64_t p, last;

	if (far - addr >= len)
		return (0);
	last = addr + len - 1;
	if (last < addr)
		return (0);
	if (!isdev(far, write, arg) || !isdev(addr, write, arg) ||
	    !isdev(last, write, arg))
		return (0);
	for (p = (addr | AF_PAGE_MASK) + 1; p > addr && p <= last;
	    p += AF_PAGE_SIZE)
		if (!isdev(p, write, arg))
			return (0);
	return (1);
}

/*
 * Single register load/store.  Returns 0 when the opcode is not one we
 * emulate (vector forms, unprivileged forms) or the target is refused,
 * 1 when done.  PRFM is skipped without an access.
 */
static __inline int
af_ldst(struct af_regs *r, uint32_t insn, uintptr_t addr, uint64_t far,
    af_isdev_t isdev, void *arg)
{
	u_int size = af_insn_size(insn), opc = af_insn_ldst_opc(insn);
	u_int rt = af_insn_rt(insn);
	u_int n = 1U << size;
	uint64_t v;

	if (size == AF_SIZE_DWORD && opc == AF_OPC_LOAD_SX64) {
		/*
		 * PRFM: no access is made, and it cannot take an alignment
		 * fault.  It is held to the same rule as every other
		 * access: its address is the faulting address and it is
		 * Device memory, or it is refused.
		 */
		return (af_target_ok(addr, 1, far, 0, isdev, arg));
	}
	if (size == AF_SIZE_DWORD && opc == AF_OPC_LOAD_SX32)
		return (0);		/* unallocated */
	if (size == AF_SIZE_WORD && opc == AF_OPC_LOAD_SX32)
		return (0);		/* unallocated */
	if (!af_target_ok(addr, n, far, opc == AF_OPC_STORE, isdev, arg))
		return (0);
	if (opc == AF_OPC_STORE) {
		mem_write(addr, n, af_getreg(r, rt, 0));
		return (1);
	}
	v = mem_read(addr, n);
	if (opc == AF_OPC_LOAD_SX64)
		v = sext(v, n * 8);				/* to 64 bits */
	else if (opc == AF_OPC_LOAD_SX32)
		v = (uint32_t)sext(v, n * 8);			/* to 32 bits */
	af_setreg(r, rt, 0, v);
	return (1);
}

/*
 * Decode and emulate one faulting load/store.  "far" is the faulting
 * address from the exception; it must lie inside the decoded access.
 * "zva_len" is the DC ZVA block size in bytes (0: unknown).  Returns 1 if
 * the instruction was emulated (the caller steps over it), 0 if it must be
 * left to fault: atomics, exclusives, acquire/release, load-literal, vector
 * forms, unprivileged forms, a decoded address that is not FAR, a target
 * that is not Device memory.  On 0 nothing has been modified.
 */
/* #lizard forgives -- one flat decode arm per A64 encoding class */
static __inline int
af_emulate(uint32_t insn, struct af_regs *r, uint64_t far, uint64_t zva_len,
    af_isdev_t isdev, void *arg)
{
	u_int rn = af_insn_rn(insn), rt = af_insn_rt(insn), size;
	uint64_t base, addr;
	int64_t imm;

	/* DC ZVA, Xt */
	if ((insn & AF_DC_ZVA_MASK) == AF_DC_ZVA_MATCH) {
		uint64_t a;

		/* The loop below stores 8 bytes: refuse a smaller block. */
		if (zva_len < 8 || (zva_len & (zva_len - 1)) != 0)
			return (0);
		a = af_getreg(r, rt, 0) & ~(zva_len - 1);
		if (!af_target_ok(a, zva_len, far, 1, isdev, arg))
			return (0);
		for (uint64_t o = 0; o < zva_len; o += 8)
			*(volatile uint64_t *)(uintptr_t)(a + o) = 0;
		return (1);
	}

	/* Load/store register, unsigned immediate (GPR). */
	if ((insn & AF_LDST_UIMM_MASK) == AF_LDST_UIMM_MATCH) {
		size = af_insn_size(insn);
		imm = (int64_t)(af_insn_imm12(insn) << size);
		addr = af_getreg(r, rn, 1) + imm;
		return (af_ldst(r, insn, addr, far, isdev, arg));
	}

	/* Load/store register, imm9: unscaled (00), post (01), pre (11). */
	if ((insn & AF_LDST_IMM9_MASK) == AF_LDST_IMM9_MATCH) {
		u_int mode = af_insn_imm9_mode(insn);

		if (mode == AF_MODE_UNPRIVILEGED)
			return (0);	/* unprivileged LDTR/STTR */
		if (af_insn_size(insn) == AF_SIZE_DWORD &&
		    af_insn_ldst_opc(insn) == AF_OPC_LOAD_SX64 &&
		    mode != AF_MODE_UNSCALED)
			return (0);	/* PRFM with an index: unallocated */
		imm = (int64_t)sext(af_insn_imm9(insn), 9);
		base = af_getreg(r, rn, 1);
		addr = (mode == AF_MODE_POST_INDEX) ? base : base + imm;
		if (!af_ldst(r, insn, addr, far, isdev, arg))
			return (0);
		if (mode != AF_MODE_UNSCALED)
			af_setreg(r, rn, 1, base + imm);
		return (1);
	}

	/* Load/store register, register offset. */
	if ((insn & AF_LDST_REGOFF_MASK) == AF_LDST_REGOFF_MATCH) {
		u_int rm = af_insn_rm(insn), option = af_insn_option(insn);
		u_int shift = af_insn_shift(insn);
		uint64_t off;

		size = af_insn_size(insn);
		if ((option & AF_EXT_WIDE_MASK) == 0)
			return (0);
		off = extend_reg(af_getreg(r, rm, 0), option,
		    shift ? size : 0);
		addr = af_getreg(r, rn, 1) + off;
		return (af_ldst(r, insn, addr, far, isdev, arg));
	}

	/* Load/store pair (GPR): no-allocate, post, offset, pre. */
	if ((insn & AF_LDST_PAIR_MASK) == AF_LDST_PAIR_MATCH) {
		u_int opc = af_insn_pair_opc(insn);
		u_int type = af_insn_pair_type(insn);
		u_int load = af_insn_pair_load(insn), n, rt2;
		uint64_t v1, v2;

		if (opc == AF_PAIR_OPC_UNALLOCATED ||
		    (opc == AF_PAIR_OPC_LDPSW && !load) ||
		    (opc == AF_PAIR_OPC_LDPSW && type == AF_PAIR_NO_ALLOCATE))
			return (0);
		n = (opc == AF_PAIR_OPC_64) ? (1U << AF_SIZE_DWORD) :
		    (1U << AF_SIZE_WORD);
		rt2 = af_insn_rt2(insn);
		imm = (int64_t)sext(af_insn_imm7(insn), 7) * n;
		base = af_getreg(r, rn, 1);
		addr = (type == AF_PAIR_POST_INDEX) ? base : base + imm;
		if (!af_target_ok(addr, 2 * n, far, !load, isdev, arg))
			return (0);
		if (load) {
			v1 = mem_read(addr, n);
			v2 = mem_read(addr + n, n);
			if (opc == AF_PAIR_OPC_LDPSW) {
				/*
				 * LDPSW writes X registers: each word is
				 * sign-extended to 64 bits.
				 */
				v1 = sext(v1, 8 * (1U << AF_SIZE_WORD));
				v2 = sext(v2, 8 * (1U << AF_SIZE_WORD));
			}
			af_setreg(r, rt, 0, v1);
			af_setreg(r, rt2, 0, v2);
		} else {
			mem_write(addr, n, af_getreg(r, rt, 0));
			mem_write(addr + n, n, af_getreg(r, rt2, 0));
		}
		if (type == AF_PAIR_POST_INDEX || type == AF_PAIR_PRE_INDEX)
			af_setreg(r, rn, 1, base + imm);
		return (1);
	}
	return (0);
}

/*
 * One faulting kernel access: the instruction that faulted, the address it
 * faulted at, and the registers it works on.  The kernel fills it from
 * the trapframe; the tests fill it by hand.
 */
struct af_fault {
	uint64_t	elr;	/* the address of the instruction */
	uint64_t	far;	/* the faulting address */
	uint64_t	x[AF_NREG];	/* the registers; the last is the link register */
	uint64_t	sp;	/* the stack pointer */
};

/*
 * The fixup of one fault: the access is emulated on the registers given,
 * and the instruction that faulted is stepped over.  Returns 1 when the
 * access was emulated, and 0 when it was refused, in which case nothing
 * is touched.
 */
static __inline int
af_fixup_fault(struct af_fault *f, uint32_t insn, uint64_t zva_len,
    af_isdev_t isdev, void *arg)
{
	struct af_regs r;
	u_int i;

	for (i = 0; i < AF_NREG; i++)
		r.x[i] = f->x[i];
	r.x[AF_REG_ZR] = 0;
	r.sp = f->sp;
	if (!af_emulate(insn, &r, f->far, zva_len, isdev, arg))
		return (0);
	for (i = 0; i < AF_NREG; i++)
		f->x[i] = r.x[i];
	f->sp = r.sp;
	af_fixup_step(&f->elr);
	return (1);
}

#endif	/* _ARM64_ALIGN_FIXUP_EMUL_H_ */
