/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Pure helpers of the arm64 kernel alignment-fault fixup: split an access
 * into naturally aligned pieces, sign extension, register-offset extension,
 * and the instruction decoder and emulator (af_emulate).  They touch only
 * the addresses and the register file they are given, and ask the caller
 * whether an address is Device memory, so they can be tested from userland.
 */

#ifndef	_ARM64_ALIGN_FIXUP_SUBR_H_
#define	_ARM64_ALIGN_FIXUP_SUBR_H_

#include <sys/types.h>
#include <sys/endian.h>

/*
 * The instruction fields of the A64 load/store classes the decoder
 * handles, named after the fields of the Arm Architecture Reference
 * Manual.  Every constant says which instruction bits it comes from.
 */

/* size (bits 31:30): the access is 1 << size bytes wide. */
enum af_size {
	AF_SIZE_BYTE = 0,	/* size = 00: 1 byte */
	AF_SIZE_HALF = 1,	/* size = 01: 2 bytes */
	AF_SIZE_WORD = 2,	/* size = 10: 4 bytes */
	AF_SIZE_DWORD = 3	/* size = 11: 8 bytes */
};

/*
 * opc (bits 23:22) of the single-register load/store classes.  opc = 10
 * sign-extends to 64 bits, except with a doubleword size, where it is
 * PRFM; opc = 11 sign-extends to 32 bits and is unallocated with a word
 * or a doubleword size.
 */
enum af_ldst_opc {
	AF_OPC_STORE = 0,	/* opc = 00: store */
	AF_OPC_LOAD = 1,	/* opc = 01: load, zero-extending */
	AF_OPC_LOAD_SX64 = 2,	/* opc = 10: load, sign-extending to 64 */
	AF_OPC_LOAD_SX32 = 3	/* opc = 11: load, sign-extending to 32 */
};

/*
 * opc (bits 31:30) of the load/store pair class.  opc = 01 is the
 * sign-extending 32-bit pair load; its store form (STGP) is refused.
 */
enum af_pair_opc {
	AF_PAIR_OPC_32 = 0,	/* opc = 00: a pair of 32-bit (W) registers */
	AF_PAIR_OPC_LDPSW = 1,	/* opc = 01: a sign-extending pair load */
	AF_PAIR_OPC_64 = 2,	/* opc = 10: a pair of 64-bit (X) registers */
	AF_PAIR_OPC_UNALLOCATED = 3	/* opc = 11: unallocated */
};

/*
 * type (bits 24:23, "op2" in the Arm Architecture Reference Manual) of
 * the load/store pair class: the no-allocate forms (LDNP and STNP),
 * post-index, signed offset and pre-index.  Bit 25 is a fixed zero of
 * the class.
 */
enum af_pair_type {
	AF_PAIR_NO_ALLOCATE = 0,	/* type = 00: no-allocate */
	AF_PAIR_POST_INDEX = 1,	/* type = 01: post-index */
	AF_PAIR_OFFSET = 2,	/* type = 10: signed offset */
	AF_PAIR_PRE_INDEX = 3	/* type = 11: pre-index */
};

/*
 * option (bits 15:13) of the register-offset load/store class: how the
 * offset register is extended.  option = 011 is UXTX, the 64-bit
 * register, whatever the access size.
 */
enum af_ext_option {
	AF_EXT_UXTW = 2,	/* option = 010: 32-bit unsigned */
	AF_EXT_UXTX = 3,	/* option = 011: 64-bit unsigned */
	AF_EXT_SXTW = 6,	/* option = 110: 32-bit signed */
	AF_EXT_SXTX = 7		/* option = 111: 64-bit signed */
};

/*
 * mode (bits 11:10) of the unscaled, post-index and pre-index classes:
 * unscaled (LDUR and STUR), post-index, unprivileged (LDTR and STTR) and
 * pre-index.
 */
enum af_ldst_mode {
	AF_MODE_UNSCALED = 0,	/* mode = 00: unscaled */
	AF_MODE_POST_INDEX = 1,	/* mode = 01: post-index */
	AF_MODE_UNPRIVILEGED = 2,	/* mode = 10: unprivileged */
	AF_MODE_PRE_INDEX = 3	/* mode = 11: pre-index */
};

/* The pair type field is the two bits 24:23. */
#define	AF_PAIR_TYPE_MASK	3	/* bits 24:23 of the pair type */

/*
 * The option field of the register offset separates the 8/16-bit
 * extensions, which this class does not use, from the 32/64-bit ones.
 */
#define	AF_EXT_WIDE_MASK	2	/* option bit 1 */

/*
 * The finest translation granule that FreeBSD maps on arm64 is 4 KiB: a
 * page boundary is a place where the memory attribute can change, so an
 * access is checked at every one it crosses.
 */
#define	AF_PAGE_SHIFT		12
#define	AF_PAGE_SIZE		(1ULL << AF_PAGE_SHIFT)
#define	AF_PAGE_MASK		(AF_PAGE_SIZE - 1)

/*
 * The general-purpose registers.  Register number 31 is the zero register
 * (XZR) or the stack pointer, depending on the instruction; 30 is the
 * link register.  The registers that have a slot in the register file are
 * 0 to 30.
 */
#define	AF_REG_LR		30
#define	AF_REG_ZR		31
#define	AF_NREG			31

/*
 * The instruction classes: the mask selects the class, the value is what
 * is left of it.
 */
#define AF_DC_ZVA_MASK		0xffffffe0U	/* bits 31:5 */
#define AF_DC_ZVA_MATCH		0xd50b7420U	/* DC ZVA, Xt */
#define AF_LDST_UIMM_MASK	0x3f000000U	/* bits 29:24 */
#define AF_LDST_UIMM_MATCH	0x39000000U	/* unsigned immediate */
#define AF_LDST_IMM9_MASK	0x3f200000U	/* bits 29:24 and 21 */
#define AF_LDST_IMM9_MATCH	0x38000000U	/* imm9 */
#define AF_LDST_REGOFF_MASK	0x3f200c00U	/* bits 29:24, 21, 11:10 */
#define AF_LDST_REGOFF_MATCH	0x38200800U	/* register offset */
#define AF_LDST_PAIR_MASK	0x3e000000U	/* bits 29:25 */
#define AF_LDST_PAIR_MATCH	0x28000000U	/* load/store pair */

/*
 * The fields of an instruction, extracted once.  Each name says the class
 * the field belongs to: a field of one class means nothing in another,
 * even when it sits at the same bits.
 */

/* size (bits 31:30) of the single-register load/store classes. */
static __inline uint32_t
af_insn_size(uint32_t insn)
{
	return (insn >> 30);
}

/* opc (bits 23:22) of the single-register load/store classes. */
static __inline uint32_t
af_insn_ldst_opc(uint32_t insn)
{
	return ((insn >> 22) & 3);
}

/* Rt (bits 4:0) of the single-register and of the pair classes. */
static __inline uint32_t
af_insn_rt(uint32_t insn)
{
	return (insn & 31);
}

/* Rn (bits 9:5) of every class here. */
static __inline uint32_t
af_insn_rn(uint32_t insn)
{
	return ((insn >> 5) & 31);
}

/* Rt2 (bits 14:10) of the load/store pair class. */
static __inline uint32_t
af_insn_rt2(uint32_t insn)
{
	return ((insn >> 10) & 31);
}

/* Rm (bits 20:16) of the register-offset class. */
static __inline uint32_t
af_insn_rm(uint32_t insn)
{
	return ((insn >> 16) & 31);
}

/* option (bits 15:13) of the register-offset class. */
static __inline uint32_t
af_insn_option(uint32_t insn)
{
	return ((insn >> 13) & 7);
}

/* S (bit 12) of the register-offset class: the shift amount selector. */
static __inline uint32_t
af_insn_shift(uint32_t insn)
{
	return ((insn >> 12) & 1);
}

/* mode (bits 11:10) of the unscaled, post-index and pre-index classes. */
static __inline uint32_t
af_insn_imm9_mode(uint32_t insn)
{
	return ((insn >> 10) & 3);
}

/* imm12 (bits 21:10) of the unsigned immediate class. */
static __inline uint32_t
af_insn_imm12(uint32_t insn)
{
	return ((insn >> 10) & 0xfff);
}

/* imm9 (bits 20:12) of the unscaled, post-index and pre-index classes. */
static __inline uint32_t
af_insn_imm9(uint32_t insn)
{
	return ((insn >> 12) & 0x1ff);
}

/* imm7 (bits 21:15) of the load/store pair class. */
static __inline uint32_t
af_insn_imm7(uint32_t insn)
{
	return ((insn >> 15) & 0x7f);
}

/* opc (bits 31:30) of the load/store pair class. */
static __inline uint32_t
af_insn_pair_opc(uint32_t insn)
{
	return (insn >> 30);
}

/* type (bits 24:23) of the load/store pair class. */
static __inline uint32_t
af_insn_pair_type(uint32_t insn)
{
	return ((insn >> 23) & AF_PAIR_TYPE_MASK);
}

/* L (bit 22) of the load/store pair class: the load bit. */
static __inline uint32_t
af_insn_pair_load(uint32_t insn)
{
	return ((insn >> 22) & 1);
}

/* Naturally aligned pieces, little-endian (explicitly, on any host). */
static __inline uint64_t
mem_read(uintptr_t a, u_int n)
{
	uint64_t v = 0;
	u_int off = 0, c;

	while (off < n) {
		uintptr_t p = a + off;

		if ((p & 7) == 0 && n - off >= 8) {
			v |= le64toh(*(volatile uint64_t *)p) << (off * 8);
			c = 8;
		} else if ((p & 3) == 0 && n - off >= 4) {
			v |= (uint64_t)le32toh(*(volatile uint32_t *)p) <<
			    (off * 8);
			c = 4;
		} else if ((p & 1) == 0 && n - off >= 2) {
			v |= (uint64_t)le16toh(*(volatile uint16_t *)p) <<
			    (off * 8);
			c = 2;
		} else {
			v |= (uint64_t)*(volatile uint8_t *)p << (off * 8);
			c = 1;
		}
		off += c;
	}
	return (v);
}

static __inline void
mem_write(uintptr_t a, u_int n, uint64_t v)
{
	u_int off = 0, c;

	while (off < n) {
		uintptr_t p = a + off;
		uint64_t s = (off < 8) ? v >> (off * 8) : 0;

		if ((p & 7) == 0 && n - off >= 8) {
			*(volatile uint64_t *)p = htole64(s);
			c = 8;
		} else if ((p & 3) == 0 && n - off >= 4) {
			*(volatile uint32_t *)p = htole32((uint32_t)s);
			c = 4;
		} else if ((p & 1) == 0 && n - off >= 2) {
			*(volatile uint16_t *)p = htole16((uint16_t)s);
			c = 2;
		} else {
			*(volatile uint8_t *)p = (uint8_t)s;
			c = 1;
		}
		off += c;
	}
}

static __inline uint64_t
sext(uint64_t v, u_int bits)
{
	uint64_t m = 1ULL << (bits - 1);

	v &= (bits == 64) ? ~0ULL : ((1ULL << bits) - 1);
	return ((v ^ m) - m);
}

static __inline uint64_t
extend_reg(uint64_t v, u_int option, u_int shift)
{
	switch (option) {
	case AF_EXT_UXTW:
		v = (uint32_t)v;
		break;
	case AF_EXT_UXTX:
		break;
	case AF_EXT_SXTW:
		v = (uint64_t)(int64_t)(int32_t)v;
		break;
	case AF_EXT_SXTX:
		break;
	default:
		return (0);
	}
	return (v << shift);
}

/*
 * The memory attribute byte, as MAIR_EL1 holds it for one attribute and
 * as PAR_EL1.ATTR reports it: the same encoding.  The upper nibble is
 * 0000 for Device memory of any kind (Device-nGnRnE 0x00, Device-nGnRE
 * 0x04, Device-nGRE 0x08, Device-GRE 0x0c) and not 0000 for Normal
 * memory.
 */
#define	AF_MAIR_ATTR_MASK		0xff
#define	AF_MAIR_DEVICE_TYPE_MASK	0xf0

/*
 * Is a PAR_EL1.ATTR byte Device memory?  The byte is the attribute
 * encoding that the MMU used, not an index into MAIR_EL1; every
 * Device attribute is Device, whatever its gathering, reordering and
 * early write acknowledgement.
 */
static __inline int
af_attr_is_device(uint64_t attr)
{
	return (((attr & AF_MAIR_ATTR_MASK) & AF_MAIR_DEVICE_TYPE_MASK) == 0);
}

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

#endif	/* _ARM64_ALIGN_FIXUP_SUBR_H_ */
