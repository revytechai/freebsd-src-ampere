/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The access half of the arm64 kernel alignment-fault fixup: split an access
 * into naturally aligned pieces, read and write them, sign extension and
 * register-offset extension.  The fields of the instructions are in
 * align_fixup_fields.h.
 */

#ifndef	_ARM64_ALIGN_FIXUP_INSN_H_
#define	_ARM64_ALIGN_FIXUP_INSN_H_

#include <sys/param.h>
#include <sys/types.h>
#include <sys/endian.h>

#include "align_fixup_fields.h"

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
/*
 * The EL1 exception return does not reload these: x18 to x28.  The restore of
 * the trapframe in exception.S loads x0 to x17, x29, the link register and,
 * through x18, the stack pointer.
 */
#define	AF_REG_KEPT_FIRST	18
#define	AF_REG_KEPT_LAST	28
#define	AF_REG_ZR		31
#define	AF_NREG			31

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
/* A load/store pair moves two registers. */
#define	AF_PAIR_REGS		2
/* Bits in a general register: the width a value is sign-extended to. */
#define	AF_XREG_BITS		64
/* Bits in a word: the width LDPSW sign-extends from. */
#define	AF_WORD_BITS		(AF_BITS_PER_BYTE * AF_PIECE_WORD)

/* An A64 instruction is one 32-bit word, aligned to its width. */
#define	AF_INSN_BYTES		4
#define	AF_INSN_ALIGN_MASK	AF_ALIGN_MASK(AF_INSN_BYTES)

/* The widths a piece can have, widest first; a byte is what is left. */
static const u_int af_piece_widths[] = {
	AF_PIECE_DWORD, AF_PIECE_WORD, AF_PIECE_HALF
};

/*
 * The widest naturally aligned piece that starts at p and fits in the
 * "left" bytes that remain.
 */
static __inline u_int
af_piece(uintptr_t p, u_int left)
{
	u_int i;

	for (i = 0; i < nitems(af_piece_widths); i++)
		if ((p & AF_ALIGN_MASK(af_piece_widths[i])) == 0 &&
		    left >= af_piece_widths[i])
			return (af_piece_widths[i]);
	return (AF_PIECE_BYTE);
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
		/* n is at most a dword, so off is below it: no shift wraps. */
		uint64_t s = v >> (off * AF_BITS_PER_BYTE);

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

	v &= (bits == AF_XREG_BITS) ? ~0ULL : ((1ULL << bits) - 1);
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
