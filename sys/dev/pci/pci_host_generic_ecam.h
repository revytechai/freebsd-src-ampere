/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The aligned 32-bit configuration space reads of the generic ECAM PCIe host
 * driver: pure helpers, so that they can be tested from userland.  See
 * ampere_altra(4) section 2.
 */

#ifndef	__PCI_HOST_GENERIC_ECAM_H_
#define	__PCI_HOST_GENERIC_ECAM_H_

#include <sys/types.h>

/* The width of a configuration space access, in bytes. */
enum pcie_ecam_width {
	PCIE_ECAM_WIDTH_BYTE = 1,	/* an 8-bit access */
	PCIE_ECAM_WIDTH_WORD = 2,	/* a 16-bit access */
	PCIE_ECAM_WIDTH_DWORD = 4	/* a 32-bit access */
};

/* The byte lane of a configuration register inside the dword that holds it. */
enum pcie_ecam_lane {
	PCIE_ECAM_LANE_0 = 0,	/* the first byte of the dword */
	PCIE_ECAM_LANE_1 = 1,	/* the second byte */
	PCIE_ECAM_LANE_2 = 2,	/* the third byte */
	PCIE_ECAM_LANE_3 = 3	/* the last byte */
};

/* How a configuration register is read from the ECAM window. */
enum pcie_ecam_mode {
	PCIE_ECAM_MODE_AS_ASKED = 0,	/* the width that was asked for */
	PCIE_ECAM_MODE_ALIGNED_DWORD	/* the aligned dword, then its lane */
};

/* The low two bits of a configuration offset: the lane it starts in. */
#define	PCIE_ECAM_LANE_MASK		3
/* How far a lane is shifted up to reach its byte inside a dword. */
#define	PCIE_ECAM_BITS_PER_BYTE		8
/* The value of a byte wide register: the one byte of its lane. */
#define	PCIE_ECAM_BYTE_MASK		0xff
/* The value of a word wide register: the two bytes of its lanes. */
#define	PCIE_ECAM_WORD_MASK		0xffff
/* What a read answers when it cannot be answered: all ones. */
#define	PCIE_ECAM_READ_FAILED		(~0U)

/* The lane of the dword that the configuration register at "offset" is in. */
static __inline u_int
pcie_ecam_lane(uint64_t offset)
{

	return ((u_int)(offset & PCIE_ECAM_LANE_MASK));
}

/* The offset of the dword that holds the configuration register at "offset". */
static __inline uint64_t
pcie_ecam_dword_offset(uint64_t offset)
{

	return (offset & ~(uint64_t)PCIE_ECAM_LANE_MASK);
}

/* The value of a "bytes" wide register at "offset", taken from its dword. */
static __inline uint32_t
pcie_ecam_extract(uint32_t dword, uint64_t offset, int bytes)
{
	u_int shift;

	shift = pcie_ecam_lane(offset) * PCIE_ECAM_BITS_PER_BYTE;
	switch (bytes) {
	case PCIE_ECAM_WIDTH_BYTE:
		return ((dword >> shift) & PCIE_ECAM_BYTE_MASK);
	case PCIE_ECAM_WIDTH_WORD:
		/* A word in the last lane needs a byte of the next dword. */
		if (pcie_ecam_lane(offset) == PCIE_ECAM_LANE_3)
			return (PCIE_ECAM_READ_FAILED);
		return ((dword >> shift) & PCIE_ECAM_WORD_MASK);
	case PCIE_ECAM_WIDTH_DWORD:
		/* A dword is as wide as the read: the first lane only. */
		if (pcie_ecam_lane(offset) != PCIE_ECAM_LANE_0)
			return (PCIE_ECAM_READ_FAILED);
		return (dword);
	default:
		return (PCIE_ECAM_READ_FAILED);
	}
}

/* Reads the ECAM window at an offset and a width, in host byte order. */
typedef uint32_t (*pcie_ecam_rd_t)(void *arg, uint64_t offset, int width);

/* Read a "bytes" wide register at "offset"; see ampere_altra(4) section 2. */
static __inline uint32_t
pcie_ecam_read(enum pcie_ecam_mode mode, pcie_ecam_rd_t rd, void *arg,
    uint64_t offset, int bytes)
{
	uint32_t dword;

	switch (bytes) {
	case PCIE_ECAM_WIDTH_BYTE:
	case PCIE_ECAM_WIDTH_WORD:
	case PCIE_ECAM_WIDTH_DWORD:
		break;
	default:
		/* Not a width a configuration register is read with. */
		return (PCIE_ECAM_READ_FAILED);
	}
	if (mode != PCIE_ECAM_MODE_ALIGNED_DWORD)
		return (rd(arg, offset, bytes));
	dword = rd(arg, pcie_ecam_dword_offset(offset), PCIE_ECAM_WIDTH_DWORD);
	return (pcie_ecam_extract(dword, offset, bytes));
}

#endif	/* __PCI_HOST_GENERIC_ECAM_H_ */
