/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Quirks of the generic ECAM PCIe host driver, and the pure helpers that
 * implement them.  Nothing here touches hardware, so the file can be
 * included from a userland test as well as from the kernel.
 *
 * The quirk this file exists for: on some platforms a PCIe
 * configuration space read narrower than 32 bits returns wrong data.  A
 * device behind a PCIe switch then reads as device 0, class 0, and is
 * never attached.  The way around it is to read every configuration
 * register as an aligned 32-bit read of the ECAM window and to take the
 * bytes that are wanted out of that dword by hand.
 *
 * The bit that turns this on is PCIE_ECAM_32BIT_READ_QUIRK.  It is set
 * by the platform quirk registry, which knows the platforms that need
 * it; the table in pci_acpi_oem_quirks() below holds the quirks of the
 * host bridges that are told by their own table ids.  The quirk changes
 * reads only: the writes of every width work and are left alone.
 */

#ifndef __PCI_HOST_GENERIC_QUIRKS_H_
#define	__PCI_HOST_GENERIC_QUIRKS_H_

#include <sys/types.h>
#ifdef _KERNEL
#include <sys/systm.h>
#else
#include <string.h>
#endif

/* Quirks */
#define	PCIE_ECAM_DESIGNWARE_QUIRK	(1 << 0)
/* Child will map resources to access config registers */
#define	PCIE_CUSTOM_CONFIG_SPACE_QUIRK	(1 << 1)
/*
 * Only aligned 32-bit config space reads return correct data; 8- and
 * 16-bit reads are done as a 32-bit read and the lane is extracted.
 * Writes of every width work and are left alone.
 */
#define	PCIE_ECAM_32BIT_READ_QUIRK	(1 << 2)

#define	PCI_ACPI_OEM_ID_SIZE		6
#define	PCI_ACPI_OEM_TABLE_ID_SIZE	8

/*
 * The width of a configuration space access, in bytes.  These are the
 * only widths a configuration register may be read with.
 */
enum pcie_ecam_width {
	PCIE_ECAM_WIDTH_BYTE = 1,	/* an 8-bit access */
	PCIE_ECAM_WIDTH_WORD = 2,	/* a 16-bit access */
	PCIE_ECAM_WIDTH_DWORD = 4	/* a 32-bit access */
};

/*
 * The byte lane of a configuration register inside the dword that holds
 * it.  Lane 0 is the first byte of the dword and lane 3 the last, so a
 * lane holds one byte, and a register wider than a byte has to fit in
 * what is left of the dword from its lane onwards.
 */
enum pcie_ecam_lane {
	PCIE_ECAM_LANE_0 = 0,	/* first byte of the dword */
	PCIE_ECAM_LANE_1 = 1,	/* second byte of the dword */
	PCIE_ECAM_LANE_2 = 2,	/* third byte of the dword */
	PCIE_ECAM_LANE_3 = 3	/* last byte of the dword */
};

/*
 * The low bits of a configuration register offset.  They name the byte
 * lane the register starts in, and clearing them is what aligns an
 * offset to the dword that holds the register.  They are the same two
 * bits, so one is defined in terms of the other.
 */
#define	PCIE_ECAM_LANE_MASK		3
#define	PCIE_ECAM_DWORD_ALIGN_MASK	PCIE_ECAM_LANE_MASK
/* How far a lane is shifted up to reach its byte inside a dword. */
#define	PCIE_ECAM_BITS_PER_BYTE		8
/* The value of a byte wide register: the one byte of its lane. */
#define	PCIE_ECAM_BYTE_MASK		0xff
/* The value of a word wide register: the two bytes of its lanes. */
#define	PCIE_ECAM_WORD_MASK		0xffff
/*
 * What a configuration read answers when it cannot be answered: all
 * ones, the same as the configuration space of a device that is not
 * there.
 */
#define	PCIE_ECAM_READ_FAILED		(~0U)

/*
 * The lane of the dword that the configuration register at ECAM offset
 * "offset" starts in.  Only the low bits of the offset matter: the
 * register is in the dword that the offset, with those bits cleared,
 * names.  The ECAM offset is the one source of the lane, so that the lane
 * and the dword that is read cannot disagree.
 */
static __inline u_int
pcie_ecam_lane(uint64_t offset)
{

	return ((u_int)(offset & PCIE_ECAM_LANE_MASK));
}

/*
 * The offset of the dword that holds the configuration register at
 * offset "offset", that is the offset with its lane bits cleared.
 */
static __inline uint64_t
pcie_ecam_dword_offset(uint64_t offset)
{

	return (offset & ~(uint64_t)PCIE_ECAM_DWORD_ALIGN_MASK);
}

/*
 * The value of a "bytes"-wide config register at ECAM offset "offset",
 * taken from the aligned dword "dword" that contains it (already in host
 * byte order).  Only the low two bits of the offset are used: they select
 * the byte lane.  A register that does not fit inside its dword (a word
 * at lane 3, a dword at any lane but 0), or an unsupported width, reads
 * as all-ones.
 */
static __inline uint32_t
pcie_ecam_extract(uint32_t dword, uint64_t offset, int bytes)
{
	u_int shift;

	shift = pcie_ecam_lane(offset) * PCIE_ECAM_BITS_PER_BYTE;
	switch (bytes) {
	case PCIE_ECAM_WIDTH_BYTE:
		return ((dword >> shift) & PCIE_ECAM_BYTE_MASK);
	case PCIE_ECAM_WIDTH_WORD:
		/*
		 * A word in the last lane of the dword would need a fifth
		 * byte, and that byte is in the next dword, so the word
		 * does not fit in the one that was read.
		 */
		if (pcie_ecam_lane(offset) == PCIE_ECAM_LANE_3)
			return (PCIE_ECAM_READ_FAILED);
		return ((dword >> shift) & PCIE_ECAM_WORD_MASK);
	case PCIE_ECAM_WIDTH_DWORD:
		/*
		 * A dword is as wide as the dword that was read, so it
		 * can only start in the first lane of it.
		 */
		if (pcie_ecam_lane(offset) != PCIE_ECAM_LANE_0)
			return (PCIE_ECAM_READ_FAILED);
		return (dword);
	default:
		return (PCIE_ECAM_READ_FAILED);
	}
}

/*
 * Read a config register of "bytes" width at ECAM "offset".  "rd" reads
 * the window at an offset and a width and returns the value in host byte
 * order.  With PCIE_ECAM_32BIT_READ_QUIRK every read is the aligned dword
 * that holds the register, whatever the width asked for, and the lane is
 * taken from the offset, which is the only source of it; without it the
 * read is exactly as asked.
 */
typedef uint32_t (*pcie_ecam_rd_t)(void *arg, uint64_t offset, int width);

static __inline uint32_t
pcie_ecam_read(uint32_t quirks, pcie_ecam_rd_t rd, void *arg,
    uint64_t offset, int bytes)
{

	if (bytes != PCIE_ECAM_WIDTH_BYTE &&
	    bytes != PCIE_ECAM_WIDTH_WORD &&
	    bytes != PCIE_ECAM_WIDTH_DWORD)
		return (PCIE_ECAM_READ_FAILED);
	if ((quirks & PCIE_ECAM_32BIT_READ_QUIRK) != 0)
		return (pcie_ecam_extract(rd(arg,
		    pcie_ecam_dword_offset(offset), PCIE_ECAM_WIDTH_DWORD),
		    offset, bytes));
	return (rd(arg, offset, bytes));
}

/*
 * The quirks of the host bridges described by an ACPI MCFG table with the
 * given header fields.  The ids are compared over their full fixed width,
 * so the table spells them with their space padding.  A row matches any
 * OEM revision of its table.
 */
static __inline uint32_t
pci_acpi_oem_quirks(const char *oem_id, const char *oem_table_id)
{
	static const struct {
		/* The ids are stored with their terminating NUL. */
		char		oem_id[PCI_ACPI_OEM_ID_SIZE + 1];
		char		oem_table_id[PCI_ACPI_OEM_TABLE_ID_SIZE + 1];
		uint32_t	quirks;
	} quirks[] = {
		{ "MRVL  ", "CN9130  ", PCIE_ECAM_DESIGNWARE_QUIRK },
		{ "MRVL  ", "CN913X  ", PCIE_ECAM_DESIGNWARE_QUIRK },
		{ "MVEBU ", "ARMADA7K", PCIE_ECAM_DESIGNWARE_QUIRK },
		{ "MVEBU ", "ARMADA8K", PCIE_ECAM_DESIGNWARE_QUIRK },
		{ "MVEBU ", "CN9130  ", PCIE_ECAM_DESIGNWARE_QUIRK },
		{ "MVEBU ", "CN9131  ", PCIE_ECAM_DESIGNWARE_QUIRK },
		{ "MVEBU ", "CN9132  ", PCIE_ECAM_DESIGNWARE_QUIRK },
	};
	uint32_t found;
	u_int i;

	found = 0;
	for (i = 0; i < sizeof(quirks) / sizeof(quirks[0]); i++) {
		if (memcmp(oem_id, quirks[i].oem_id,
		    PCI_ACPI_OEM_ID_SIZE) != 0)
			continue;
		if (memcmp(oem_table_id, quirks[i].oem_table_id,
		    PCI_ACPI_OEM_TABLE_ID_SIZE) != 0)
			continue;
		found |= quirks[i].quirks;
	}
	return (found);
}

#endif /* __PCI_HOST_GENERIC_QUIRKS_H_ */
