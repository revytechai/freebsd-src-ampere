/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The emulator half of the arm64 kernel alignment-fault fixup: the register
 * file, the instruction decoder and emulator (af_emulate), and the rules of the
 * production path.
 */

#ifndef	_ARM64_ALIGN_FIXUP_EMUL_H_
#define	_ARM64_ALIGN_FIXUP_EMUL_H_

#include "align_fixup_insn.h"
#include "align_fixup_refusal.h"

/*
 * The register file the emulator works on. x[AF_REG_LR] is the link register;
 * register number AF_REG_ZR has no slot and always reads as zero (XZR); "sp" is
 * the stack pointer.
 */
struct af_regs {
	uint64_t	x[AF_NREG];
	uint64_t	sp;
};

/*
 * The rules of the production path of the fixup, so that they can be tested
 * from userland.
 */

/*
 * May the fixup step over the instruction at elr?  It must be an instruction of
 * the kernel, and aligned to four bytes.  The answer is AF_REFUSE_NONE where it
 * may, and the reason where it may not: an address below the kernel is not at
 * a kernel address whatever its alignment, and one inside it that is not a
 * multiple of four is not aligned.
 */
static __inline enum af_refusal
af_kern_pc_why(uint64_t elr, uint64_t kernel_start)
{

	if (elr < kernel_start)
		return (AF_REFUSE_PC);
	if ((elr & AF_INSN_ALIGN_MASK) != 0)
		return (AF_REFUSE_PC_ALIGN);
	return (AF_REFUSE_NONE);
}

/*
 * The fixup is done: the instruction that faulted is stepped over, so that the
 * kernel does not take the same fault again.
 */
static __inline void
af_fixup_step(uint64_t *elr)
{

	*elr += AF_INSN_BYTES;
}

/* Does the EL1 exception return keep this register as it is?  x18 to x28. */
static __inline int
af_reg_kept(u_int n)
{

	return (n >= AF_REG_KEPT_FIRST && n <= AF_REG_KEPT_LAST);
}

/*
 * Declines an access, saying why in "*why" where the caller wants to know.
 * Always returns 0, the refusal.
 */
static __inline int
af_refuse(enum af_refusal *why, enum af_refusal reason)
{

	if (why != NULL)
		*why = reason;
	return (0);
}

/*
 * Is the memory at addr a Device mapping of a bulk window, for this access
 * type?  Only those mappings are emulated; see pcie_device_mappings(4).
 */
typedef int (*af_is_bulk_t)(uint64_t addr, int write, void *arg);

static __inline uint64_t
af_getreg(const struct af_regs *r, u_int n, int use_sp)
{
	if (n != AF_REG_ZR)
		return (r->x[n]);
	return (use_sp ? r->sp : 0);
}

static __inline void
af_setreg(struct af_regs *r, u_int n, int use_sp, uint64_t v)
{
	if (n != AF_REG_ZR)
		r->x[n] = v;
	else if (use_sp)
		r->sp = v;
}

/*
 * Is the faulting address in the decoded access, and is every page it touches
 * a bulk window?  See pcie_device_mappings(4).
 */
static __inline int
af_target_ok(uint64_t addr, uint64_t len, uint64_t far, int write,
    af_is_bulk_t is_bulk, void *arg, enum af_refusal *why)
{
	uint64_t p, last;

	if (far - addr >= len)
		return (af_refuse(why, AF_REFUSE_FAULT_ADDRESS));
	last = addr + len - 1;
	if (last < addr)
		return (af_refuse(why, AF_REFUSE_WRAP));
	if (!is_bulk(far, write, arg) || !is_bulk(addr, write, arg) ||
	    !is_bulk(last, write, arg))
		return (af_refuse(why, AF_REFUSE_NOT_BULK_DEVICE));
	for (p = (addr | AF_PAGE_MASK) + 1; p > addr && p <= last;
	    p += AF_PAGE_SIZE)
		if (!is_bulk(p, write, arg))
			return (af_refuse(why, AF_REFUSE_NOT_BULK_DEVICE));
	return (1);
}

/*
 * Single register load/store. Returns 0 when the opcode is not one we emulate
 * (vector forms, unprivileged forms, a prefetch) or the target is refused, 1
 * when done.
 */
static __inline int
af_ldst(struct af_regs *r, uint32_t insn, uintptr_t addr, uint64_t far,
    af_is_bulk_t is_bulk, void *arg, enum af_refusal *why)
{
	u_int size = af_insn_size(insn), opc = af_insn_ldst_opc(insn);
	u_int rt = af_insn_rt(insn);
	u_int n = 1U << size;
	uint64_t v;

	/* PRFM makes no access: it cannot be the instruction that faulted. */
	if (size == AF_SIZE_8BYTES && opc == AF_OPC_LOAD_SX64)
		return (af_refuse(why, AF_REFUSE_PREFETCH));
	/* Sign extension to 32 bits of a word or more is unallocated. */
	if (opc == AF_OPC_LOAD_SX32 && size >= AF_SIZE_4BYTES)
		return (af_refuse(why, AF_REFUSE_FORM));
	/* The exception return would drop a load into a register it keeps. */
	if (opc != AF_OPC_STORE && af_reg_kept(rt))
		return (af_refuse(why, AF_REFUSE_KEPT_REGISTER));
	if (!af_target_ok(addr, n, far, opc == AF_OPC_STORE, is_bulk, arg, why))
		return (0);
	if (opc == AF_OPC_STORE) {
		af_mem_write(addr, n, af_getreg(r, rt, 0));
		return (1);
	}
	v = af_mem_read(addr, n);
	/* The sign extension is to 64 bits, or to 32 bits for opc = 11. */
	if (opc == AF_OPC_LOAD_SX64)
		v = af_sext(v, n * AF_BITS_PER_BYTE);
	else if (opc == AF_OPC_LOAD_SX32)
		v = (uint32_t)af_sext(v, n * AF_BITS_PER_BYTE);
	af_setreg(r, rt, 0, v);
	return (1);
}

/* DC ZVA, Xt: the block is zeroed in eight-byte pieces. */
static __inline int
af_dczva(struct af_regs *r, uint32_t insn, uint64_t far, uint64_t zva_len,
    af_is_bulk_t is_bulk, void *arg, enum af_refusal *why)
{
	uint64_t a, o;

	/* The loop below stores one piece at a time: refuse a smaller block. */
	if (zva_len < AF_PIECE_DWORD || (zva_len & (zva_len - 1)) != 0)
		return (af_refuse(why, AF_REFUSE_ZVA_BLOCK));
	a = af_getreg(r, af_insn_rt(insn), 0) & ~(zva_len - 1);
	if (!af_target_ok(a, zva_len, far, 1, is_bulk, arg, why))
		return (0);
	for (o = 0; o < zva_len; o += AF_PIECE_DWORD)
		*(volatile uint64_t *)(uintptr_t)(a + o) = 0;
	return (1);
}

/* Load/store register, unsigned immediate (GPR). */
static __inline int
af_uimm(struct af_regs *r, uint32_t insn, uint64_t far, af_is_bulk_t is_bulk,
    void *arg, enum af_refusal *why)
{
	u_int size = af_insn_size(insn);
	uint64_t addr;

	addr = af_getreg(r, af_insn_rn(insn), 1) +
	    (int64_t)(af_insn_imm12(insn) << size);
	return (af_ldst(r, insn, addr, far, is_bulk, arg, why));
}

/* Load/store register, imm9: unscaled (00), post (01), pre (11). */
static __inline int
af_imm9(struct af_regs *r, uint32_t insn, uint64_t far, af_is_bulk_t is_bulk,
    void *arg, enum af_refusal *why)
{
	u_int mode = af_insn_imm9_mode(insn), rn = af_insn_rn(insn);
	uint64_t base, addr;
	int64_t imm;

	if (mode == AF_MODE_UNPRIVILEGED)	/* unprivileged LDTR/STTR */
		return (af_refuse(why, AF_REFUSE_FORM));
	if (af_insn_size(insn) == AF_SIZE_8BYTES &&
	    af_insn_ldst_opc(insn) == AF_OPC_LOAD_SX64 &&
	    mode != AF_MODE_UNSCALED)	/* PRFM with an index: unallocated */
		return (af_refuse(why, AF_REFUSE_FORM));
	if (mode != AF_MODE_UNSCALED && af_reg_kept(rn))
		/* the return would drop the write back */
		return (af_refuse(why, AF_REFUSE_KEPT_REGISTER));
	imm = (int64_t)af_sext(af_insn_imm9(insn), AF_IMM9_BITS);
	base = af_getreg(r, rn, 1);
	addr = (mode == AF_MODE_POST_INDEX) ? base : base + imm;
	if (!af_ldst(r, insn, addr, far, is_bulk, arg, why))
		return (0);
	if (mode != AF_MODE_UNSCALED)
		af_setreg(r, rn, 1, base + imm);
	return (1);
}

/* Load/store register, register offset. */
static __inline int
af_regoff(struct af_regs *r, uint32_t insn, uint64_t far, af_is_bulk_t is_bulk,
    void *arg, enum af_refusal *why)
{
	u_int option = af_insn_option(insn), size = af_insn_size(insn);
	uint64_t off, addr;

	if ((option & AF_EXT_WIDE_MASK) == 0)
		return (af_refuse(why, AF_REFUSE_FORM));
	off = af_extend_reg(af_getreg(r, af_insn_rm(insn), 0), option,
	    af_insn_shift(insn) ? size : 0);
	addr = af_getreg(r, af_insn_rn(insn), 1) + off;
	return (af_ldst(r, insn, addr, far, is_bulk, arg, why));
}

/* Load/store pair (GPR): no-allocate, post, offset, pre. */
static __inline int
af_pair(struct af_regs *r, uint32_t insn, uint64_t far, af_is_bulk_t is_bulk,
    void *arg, enum af_refusal *why)
{
	u_int opc = af_insn_pair_opc(insn), type = af_insn_pair_type(insn);
	u_int load = af_insn_pair_load(insn), n, rn = af_insn_rn(insn);
	u_int rt = af_insn_rt(insn), rt2 = af_insn_rt2(insn);
	uint64_t v1, v2, base, addr;
	int64_t imm;

	if (opc == AF_PAIR_OPC_UNALLOCATED ||
	    (opc == AF_PAIR_OPC_LDPSW && !load) ||
	    (opc == AF_PAIR_OPC_LDPSW && type == AF_PAIR_NO_ALLOCATE))
		return (af_refuse(why, AF_REFUSE_FORM));
	n = (opc == AF_PAIR_OPC_64) ? (1U << AF_SIZE_8BYTES) :
	    (1U << AF_SIZE_4BYTES);
	if ((load && (af_reg_kept(rt) || af_reg_kept(rt2))) ||
	    ((type == AF_PAIR_POST_INDEX || type == AF_PAIR_PRE_INDEX) &&
	    af_reg_kept(rn)))	/* the return would drop a register */
		return (af_refuse(why, AF_REFUSE_KEPT_REGISTER));
	imm = (int64_t)af_sext(af_insn_imm7(insn), AF_IMM7_BITS) * n;
	base = af_getreg(r, rn, 1);
	addr = (type == AF_PAIR_POST_INDEX) ? base : base + imm;
	if (!af_target_ok(addr, AF_PAIR_REGS * n, far, !load, is_bulk, arg,
	    why))
		return (0);
	if (load) {
		v1 = af_mem_read(addr, n);
		v2 = af_mem_read(addr + n, n);
		if (opc == AF_PAIR_OPC_LDPSW) {
			/* LDPSW: each word is sign-extended to 64 bits. */
			v1 = af_sext(v1, AF_WORD_BITS);
			v2 = af_sext(v2, AF_WORD_BITS);
		}
		af_setreg(r, rt, 0, v1);
		af_setreg(r, rt2, 0, v2);
	} else {
		af_mem_write(addr, n, af_getreg(r, rt, 0));
		af_mem_write(addr + n, n, af_getreg(r, rt2, 0));
	}
	if (type == AF_PAIR_POST_INDEX || type == AF_PAIR_PRE_INDEX)
		af_setreg(r, rn, 1, base + imm);
	return (1);
}

/*
 * Decode and emulate one faulting load/store.  "far" is the fault address,
 * which must lie in the access; "zva_len" is the DC ZVA block size in bytes,
 * or 0.  Returns 1 when the access was emulated and 0 when it was refused, and
 * "why" (which may be NULL) says which check refused it.
 */
static __inline int
af_emulate(uint32_t insn, struct af_regs *r, uint64_t far, uint64_t zva_len,
    af_is_bulk_t is_bulk, void *arg, enum af_refusal *why)
{

	if (why != NULL)
		*why = AF_REFUSE_NONE;
	if ((insn & AF_DC_ZVA_MASK) == AF_DC_ZVA_MATCH)
		return (af_dczva(r, insn, far, zva_len, is_bulk, arg, why));
	if ((insn & AF_LDST_UIMM_MASK) == AF_LDST_UIMM_MATCH)
		return (af_uimm(r, insn, far, is_bulk, arg, why));
	if ((insn & AF_LDST_IMM9_MASK) == AF_LDST_IMM9_MATCH)
		return (af_imm9(r, insn, far, is_bulk, arg, why));
	if ((insn & AF_LDST_REGOFF_MASK) == AF_LDST_REGOFF_MATCH)
		return (af_regoff(r, insn, far, is_bulk, arg, why));
	if ((insn & AF_LDST_PAIR_MASK) == AF_LDST_PAIR_MATCH)
		return (af_pair(r, insn, far, is_bulk, arg, why));
	return (af_refuse(why, AF_REFUSE_CLASS));
}

/*
 * The size in bytes of the DC ZVA block, from dczva_line_size of machdep.c:
 * that variable holds bytes (sizeof(int) << the block size field of DCZID_EL0),
 * and 0 or less where DC ZVA is prohibited.  The emulator takes bytes.
 */
static __inline uint64_t
af_zva_block_bytes(int64_t dczva_line_size)
{

	return (dczva_line_size > 0 ? (uint64_t)dczva_line_size : 0);
}

/*
 * One faulting kernel access: the instruction that faulted, the address it
 * faulted at, and the registers it works on. The kernel fills it from the
 * trapframe; the tests fill it by hand.
 */
struct af_fault {
	uint64_t	elr;	/* the address of the instruction */
	uint64_t	far;	/* the faulting address */
	struct af_regs	regs;	/* x0 to x30 (the link register) and sp */
};

/*
 * The fixup of one fault: the access is emulated on the registers given, and
 * the instruction that faulted is stepped over. Returns 1 when the access was
 * emulated, and 0 when it was refused, in which case nothing is touched and
 * "why" (which may be NULL) says which check refused it.
 */
static __inline int
af_fixup_fault(struct af_fault *f, uint32_t insn, uint64_t zva_len,
    af_is_bulk_t is_bulk, void *arg, enum af_refusal *why)
{

	if (!af_emulate(insn, &f->regs, f->far, zva_len, is_bulk, arg, why))
		return (0);
	af_fixup_step(&f->elr);
	return (1);
}

#endif	/* _ARM64_ALIGN_FIXUP_EMUL_H_ */
