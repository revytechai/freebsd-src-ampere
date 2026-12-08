/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The instruction half of the arm64 kernel alignment-fault fixup: split an
 * access into naturally aligned pieces, sign extension, register-offset
 * extension, and the fields of the load and store forms that are emulated.
 */

#ifndef	_ARM64_ALIGN_FIXUP_INSN_H_
#define	_ARM64_ALIGN_FIXUP_INSN_H_

#include <sys/types.h>
#include <sys/endian.h>

/*
 * The instruction fields of the A64 load/store classes the decoder handles,
 * named after the fields of the Arm Architecture Reference Manual. Every
 * constant says which instruction bits it comes from.
 */

/* size (bits 31:30): the access is 1 << size bytes wide. */
enum af_size {
	AF_SIZE_BYTE = 0,	/* size = 00: 1 byte */
	AF_SIZE_HALF = 1,	/* size = 01: 2 bytes */
	AF_SIZE_WORD = 2,	/* size = 10: 4 bytes */
	AF_SIZE_DWORD = 3	/* size = 11: 8 bytes */
};

/*
 * opc (bits 23:22) of the single-register load/store classes. opc = 10 sign-
 * extends to 64 bits, except with a doubleword size, where it is PRFM; opc = 11
 * sign-extends to 32 bits and is unallocated with a word or a doubleword size.
 */
enum af_ldst_opc {
	AF_OPC_STORE = 0,	/* opc = 00: store */
	AF_OPC_LOAD = 1,	/* opc = 01: load, zero-extending */
	AF_OPC_LOAD_SX64 = 2,	/* opc = 10: load, sign-extending to 64 */
	AF_OPC_LOAD_SX32 = 3	/* opc = 11: load, sign-extending to 32 */
};

/*
 * opc (bits 31:30) of the load/store pair class. opc = 01 is the sign-extending
 * 32-bit pair load; its store form (STGP) is refused.
 */
enum af_pair_opc {
	AF_PAIR_OPC_32 = 0,	/* opc = 00: a pair of 32-bit (W) registers */
	AF_PAIR_OPC_LDPSW = 1,	/* opc = 01: a sign-extending pair load */
	AF_PAIR_OPC_64 = 2,	/* opc = 10: a pair of 64-bit (X) registers */
	AF_PAIR_OPC_UNALLOCATED = 3	/* opc = 11: unallocated */
};

/*
 * type (bits 24:23, "op2" in the Arm Architecture Reference Manual) of the
 * load/store pair class: the no-allocate forms (LDNP and STNP), post-index,
 * signed offset and pre-index. Bit 25 is a fixed zero of the class.
 */
enum af_pair_type {
	AF_PAIR_NO_ALLOCATE = 0,	/* type = 00: no-allocate */
	AF_PAIR_POST_INDEX = 1,	/* type = 01: post-index */
	AF_PAIR_OFFSET = 2,	/* type = 10: signed offset */
	AF_PAIR_PRE_INDEX = 3	/* type = 11: pre-index */
};

/*
 * option (bits 15:13) of the register-offset load/store class: how the offset
 * register is extended. option = 011 is UXTX, the 64-bit register, whatever the
 * access size.
 */
enum af_ext_option {
	AF_EXT_UXTW = 2,	/* option = 010: 32-bit unsigned */
	AF_EXT_UXTX = 3,	/* option = 011: 64-bit unsigned */
	AF_EXT_SXTW = 6,	/* option = 110: 32-bit signed */
	AF_EXT_SXTX = 7		/* option = 111: 64-bit signed */
};

/*
 * mode (bits 11:10) of the unscaled, post-index and pre-index classes: unscaled
 * (LDUR and STUR), post-index, unprivileged (LDTR and STTR) and pre-index.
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
 * The option field of the register offset separates the 8/16-bit extensions,
 * which this class does not use, from the 32/64-bit ones.
 */
#define	AF_EXT_WIDE_MASK	2	/* option bit 1 */

/*
 * The finest translation granule that FreeBSD maps on arm64 is 4 KiB: a page
 * boundary is a place where the memory attribute can change, so an access is
 * checked at every one it crosses.
 */
#define	AF_PAGE_SHIFT		12
#define	AF_PAGE_SIZE		(1ULL << AF_PAGE_SHIFT)
#define	AF_PAGE_MASK		(AF_PAGE_SIZE - 1)

/*
 * The general-purpose registers. Register number 31 is the zero register (XZR)
 * or the stack pointer, depending on the instruction; 30 is the link register.
 * The registers that have a slot in the register file are 0 to 30.
 */
#define	AF_REG_LR		30
/* The EL1 exception return does not reload these: x18 to x28. */
#define	AF_REG_KEPT_FIRST	18
#define	AF_REG_KEPT_LAST	28
#define	AF_REG_ZR		31
#define	AF_NREG			31

/*
 * The instruction classes: the mask selects the class, the value is what is
 * left of it.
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
 * The fields of an instruction, extracted once. Each name says the class the
 * field belongs to: a field of one class means nothing in another, even when it
 * sits at the same bits.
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

/*
 * An access is split into naturally aligned pieces of these widths, in bytes.
 * An address is aligned to a piece when the bits under the mask of its width
 * are zero.
 */
#define	AF_PIECE_BYTE		1
#define	AF_PIECE_HALF		2
#define	AF_PIECE_WORD		4
#define	AF_PIECE_DWORD		8
#define	AF_ALIGN_MASK(piece)	((piece) - 1)

/* Bits in a byte: the shift of one byte of a value. */
#define	AF_BITS_PER_BYTE	8
/* The widths of the signed offsets: imm9 (bits 20:12) and imm7 (bits 21:15). */
#define	AF_IMM9_BITS		9
#define	AF_IMM7_BITS		7
/* A load/store pair moves two registers. */
#define	AF_PAIR_REGS		2
/* Bits in a word: the width LDPSW sign-extends from. */
#define	AF_WORD_BITS		(AF_BITS_PER_BYTE * AF_PIECE_WORD)

/* An A64 instruction is one 32-bit word, aligned to its width. */
#define	AF_INSN_BYTES		4
#define	AF_INSN_ALIGN_MASK	AF_ALIGN_MASK(AF_INSN_BYTES)

/*
 * The widest naturally aligned piece that starts at p and fits in the
 * "left" bytes that remain.
 */
static __inline u_int
af_piece(uintptr_t p, u_int left)
{
	u_int piece;

	for (piece = AF_PIECE_DWORD; piece > AF_PIECE_BYTE; piece /= 2)
		if ((p & AF_ALIGN_MASK(piece)) == 0 && left >= piece)
			break;
	return (piece);
}

/* Naturally aligned pieces, little-endian (explicitly, on any host). */
static __inline uint64_t
af_mem_read(uintptr_t a, u_int n)
{
	uint64_t v = 0, piece_value;
	u_int off = 0, c;

	while (off < n) {
		uintptr_t p = a + off;

		c = af_piece(p, n - off);
		switch (c) {
		case AF_PIECE_DWORD:
			piece_value = le64toh(*(volatile uint64_t *)p);
			break;
		case AF_PIECE_WORD:
			piece_value = le32toh(*(volatile uint32_t *)p);
			break;
		case AF_PIECE_HALF:
			piece_value = le16toh(*(volatile uint16_t *)p);
			break;
		default:
			piece_value = *(volatile uint8_t *)p;
			break;
		}
		v |= piece_value << (off * AF_BITS_PER_BYTE);
		off += c;
	}
	return (v);
}

static __inline void
af_mem_write(uintptr_t a, u_int n, uint64_t v)
{
	u_int off = 0, c;

	while (off < n) {
		uintptr_t p = a + off;
		uint64_t s = (off < AF_PIECE_DWORD) ?
		    v >> (off * AF_BITS_PER_BYTE) : 0;

		c = af_piece(p, n - off);
		switch (c) {
		case AF_PIECE_DWORD:
			*(volatile uint64_t *)p = htole64(s);
			break;
		case AF_PIECE_WORD:
			*(volatile uint32_t *)p = htole32((uint32_t)s);
			break;
		case AF_PIECE_HALF:
			*(volatile uint16_t *)p = htole16((uint16_t)s);
			break;
		default:
			*(volatile uint8_t *)p = (uint8_t)s;
			break;
		}
		off += c;
	}
}

static __inline uint64_t
af_sext(uint64_t v, u_int bits)
{
	uint64_t m = 1ULL << (bits - 1);

	v &= (bits == 64) ? ~0ULL : ((1ULL << bits) - 1);
	return ((v ^ m) - m);
}

static __inline uint64_t
af_extend_reg(uint64_t v, u_int option, u_int shift)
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
 * The memory attribute byte, as MAIR_EL1 holds it for one attribute and as
 * PAR_EL1.ATTR reports it: the same encoding.
 */
#define	AF_MAIR_ATTR_MASK		0xff
#define	AF_MAIR_DEVICE_TYPE_MASK	0xf0

/*
 * Is a PAR_EL1.ATTR byte Device memory?  The byte is the attribute encoding
 * that the MMU used, not an index into MAIR_EL1; every Device attribute is
 * Device, whatever its gathering, reordering and early write acknowledgement.
 */
static __inline int
af_attr_is_device(uint64_t attr)
{
	return (((attr & AF_MAIR_ATTR_MASK) & AF_MAIR_DEVICE_TYPE_MASK) == 0);
}

#endif	/* _ARM64_ALIGN_FIXUP_INSN_H_ */
