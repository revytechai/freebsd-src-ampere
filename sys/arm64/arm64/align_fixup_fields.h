/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The instruction fields of the arm64 kernel alignment-fault fixup: the A64
 * load/store classes that the decoder handles, the position and width of each
 * of their fields, and the extractors that read them.  The names are those of
 * the fields in the Arm Architecture Reference Manual.
 */

#ifndef	_ARM64_ALIGN_FIXUP_FIELDS_H_
#define	_ARM64_ALIGN_FIXUP_FIELDS_H_

#include <sys/types.h>

/*
 * The values of the fields, as named constants.  Every constant says which
 * instruction bits it comes from.
 */

/* size (bits 31:30): the access is 1 << size bytes wide. */
enum af_size {
	AF_SIZE_1BYTE = 0,	/* size = 00: 1 byte */
	AF_SIZE_2BYTES = 1,	/* size = 01: 2 bytes */
	AF_SIZE_4BYTES = 2,	/* size = 10: 4 bytes */
	AF_SIZE_8BYTES = 3	/* size = 11: 8 bytes */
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

/*
 * The option field of the register offset separates the 8/16-bit extensions,
 * which this class does not use, from the 32/64-bit ones.
 */
#define	AF_EXT_WIDE_MASK	2	/* option bit 1 */

/* The widths of the signed offsets: imm9 (bits 20:12) and imm7 (bits 21:15). */
#define	AF_IMM9_BITS		9
#define	AF_IMM7_BITS		7

/*
 * The instruction classes: the mask selects the class, the value is what is
 * left of it.
 */
#define	AF_DC_ZVA_MASK		0xffffffe0U	/* bits 31:5 */
#define	AF_DC_ZVA_MATCH		0xd50b7420U	/* DC ZVA, Xt */
#define	AF_LDST_UIMM_MASK	0x3f000000U	/* bits 29:24 */
#define	AF_LDST_UIMM_MATCH	0x39000000U	/* unsigned immediate */
#define	AF_LDST_IMM9_MASK	0x3f200000U	/* bits 29:24 and 21 */
#define	AF_LDST_IMM9_MATCH	0x38000000U	/* imm9 */
#define	AF_LDST_REGOFF_MASK	0x3f200c00U	/* bits 29:24, 21, 11:10 */
#define	AF_LDST_REGOFF_MATCH	0x38200800U	/* register offset */
#define	AF_LDST_PAIR_MASK	0x3e000000U	/* bits 29:25 */
#define	AF_LDST_PAIR_MATCH	0x28000000U	/* load/store pair */

/*
 * Where each field sits in an instruction word.  A field is read by shifting
 * the word right by its SHIFT (the number of its lowest bit) and keeping the
 * bits under its MASK (one bit for each bit of its width).  A register number
 * is five bits wide wherever it is.
 */
#define	AF_REGNUM_MASK		0x1fU	/* a register number: 5 bits */

#define	AF_SIZE_SHIFT		30	/* size: bits 31:30 */
#define	AF_SIZE_MASK		0x3U
#define	AF_LDST_OPC_SHIFT	22	/* opc: bits 23:22 */
#define	AF_LDST_OPC_MASK	0x3U
#define	AF_RT_SHIFT		0	/* Rt: bits 4:0 */
#define	AF_RT_MASK		AF_REGNUM_MASK
#define	AF_RN_SHIFT		5	/* Rn: bits 9:5 */
#define	AF_RN_MASK		AF_REGNUM_MASK
#define	AF_RT2_SHIFT		10	/* Rt2: bits 14:10 */
#define	AF_RT2_MASK		AF_REGNUM_MASK
#define	AF_RM_SHIFT		16	/* Rm: bits 20:16 */
#define	AF_RM_MASK		AF_REGNUM_MASK
#define	AF_OPTION_SHIFT		13	/* option: bits 15:13 */
#define	AF_OPTION_MASK		0x7U
#define	AF_SCALE_SHIFT		12	/* S: bit 12 */
#define	AF_SCALE_MASK		0x1U
#define	AF_MODE_SHIFT		10	/* mode: bits 11:10 */
#define	AF_MODE_MASK		0x3U
#define	AF_IMM12_SHIFT		10	/* imm12: bits 21:10 */
#define	AF_IMM12_MASK		0xfffU
#define	AF_IMM9_SHIFT		12	/* imm9: bits 20:12 */
#define	AF_IMM9_MASK		((1U << AF_IMM9_BITS) - 1)
#define	AF_IMM7_SHIFT		15	/* imm7: bits 21:15 */
#define	AF_IMM7_MASK		((1U << AF_IMM7_BITS) - 1)
#define	AF_PAIR_OPC_SHIFT	30	/* opc: bits 31:30 */
#define	AF_PAIR_OPC_MASK	0x3U
#define	AF_PAIR_TYPE_SHIFT	23	/* type: bits 24:23 */
#define	AF_PAIR_TYPE_MASK	0x3U
#define	AF_PAIR_LOAD_SHIFT	22	/* L: bit 22 */
#define	AF_PAIR_LOAD_MASK	0x1U

/*
 * The fields of an instruction, extracted once.  Each name says the class the
 * field belongs to: a field of one class means nothing in another, even when it
 * sits at the same bits.  AF_INSN_FIELD_FN(name, FIELD) defines the function
 * af_insn_<name>() that reads the field whose position is AF_<FIELD>_SHIFT and
 * AF_<FIELD>_MASK.
 */
#define	AF_INSN_FIELD_FN(name, FIELD)					\
static __inline uint32_t						\
af_insn_##name(uint32_t insn)						\
{									\
	return ((insn >> AF_##FIELD##_SHIFT) & AF_##FIELD##_MASK);	\
}

/* size (bits 31:30) of the single-register load/store classes. */
AF_INSN_FIELD_FN(size, SIZE)
/* opc (bits 23:22) of the single-register load/store classes. */
AF_INSN_FIELD_FN(ldst_opc, LDST_OPC)
/* Rt (bits 4:0) of the single-register and of the pair classes. */
AF_INSN_FIELD_FN(rt, RT)
/* Rn (bits 9:5) of every class here. */
AF_INSN_FIELD_FN(rn, RN)
/* Rt2 (bits 14:10) of the load/store pair class. */
AF_INSN_FIELD_FN(rt2, RT2)
/* Rm (bits 20:16) of the register-offset class. */
AF_INSN_FIELD_FN(rm, RM)
/* option (bits 15:13) of the register-offset class. */
AF_INSN_FIELD_FN(option, OPTION)
/* S (bit 12) of the register-offset class: the shift amount selector. */
AF_INSN_FIELD_FN(shift, SCALE)
/* mode (bits 11:10) of the unscaled, post-index and pre-index classes. */
AF_INSN_FIELD_FN(imm9_mode, MODE)
/* imm12 (bits 21:10) of the unsigned immediate class. */
AF_INSN_FIELD_FN(imm12, IMM12)
/* imm9 (bits 20:12) of the unscaled, post-index and pre-index classes. */
AF_INSN_FIELD_FN(imm9, IMM9)
/* imm7 (bits 21:15) of the load/store pair class. */
AF_INSN_FIELD_FN(imm7, IMM7)
/* opc (bits 31:30) of the load/store pair class. */
AF_INSN_FIELD_FN(pair_opc, PAIR_OPC)
/* type (bits 24:23) of the load/store pair class. */
AF_INSN_FIELD_FN(pair_type, PAIR_TYPE)
/* L (bit 22) of the load/store pair class: the load bit. */
AF_INSN_FIELD_FN(pair_load, PAIR_LOAD)

#endif	/* _ARM64_ALIGN_FIXUP_FIELDS_H_ */
