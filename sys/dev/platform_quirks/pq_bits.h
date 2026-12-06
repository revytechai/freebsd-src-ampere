/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The quirks of a platform: the bits, their names and the safety set.
 */

#ifndef	_DEV_PLATFORM_QUIRKS_PQ_BITS_H_
#define	_DEV_PLATFORM_QUIRKS_PQ_BITS_H_

#include <sys/types.h>
#include <sys/errno.h>
#include <sys/sysctl.h>
#ifdef	_KERNEL
#include <sys/libkern.h>
#include <sys/systm.h>
#else
#include <string.h>
#include <strings.h>
#endif

/*
 * The quirks of a platform.  Each one is a named bit, and each has a
 * name: the sysctls and the boot line show the names, never the numbers.
 */
enum platform_quirk {
	PQ_QUIRK_NONE			= 0,
	/*
	 * The PCIe configuration space is read as aligned 32-bit reads of
	 * the ECAM window, and the bytes that are wanted are taken out of
	 * the dword by hand.  A platform whose narrow reads return wrong
	 * data needs this: a device behind a PCIe switch then reads as
	 * device 0, class 0, and is never attached.
	 */
	PQ_PCIE_ECAM_32BIT_READS	= 1 << 0,
	/*
	 * The device mappings of the platform are forced: an uncacheable
	 * or write-combining kernel mapping of a PCIe window is
	 * Device-nGnRE.  A write with discontiguous byte enables to a
	 * Normal mapping can go to the wrong address on such a platform.
	 */
	PQ_PCIE_DEVICE_MAPPINGS	= 1 << 1,
	/*
	 * The kernel emulates the alignment faults that the platform takes
	 * on Device memory: an unaligned access to Device memory faults on
	 * every implementation, and the fixup splits the access into
	 * naturally aligned pieces.
	 */
	PQ_ALIGN_FIXUP		= 1 << 2
};

/*
 * The name of each quirk.  One table, so that the sysctls, the boot line
 * and the tests cannot disagree about what a quirk is called.
 */
struct platform_quirk_name {
	unsigned int	quirk;
	const char	*name;
};

#define	PLATFORM_QUIRK_NAME_TABLE					\
	{ PQ_PCIE_ECAM_32BIT_READS, "pcie_ecam_32bit_reads" },		\
	{ PQ_PCIE_DEVICE_MAPPINGS, "pcie_device_mappings" },		\
	{ PQ_ALIGN_FIXUP, "align_fixup" }

/* The table of the names of the quirks. */
static __inline const struct platform_quirk_name *
platform_quirk_name_table(size_t *count)
{
	static const struct platform_quirk_name names[] = {
		PLATFORM_QUIRK_NAME_TABLE
	};

	if (count != NULL)
		*count = sizeof(names) / sizeof(names[0]);
	return (names);
}

/* The name of a quirk, or NULL when the bit is not one of ours. */
static __inline const char *
platform_quirk_name(unsigned int quirk)
{
	const struct platform_quirk_name *names;
	size_t count, i;

	names = platform_quirk_name_table(&count);
	for (i = 0; i < count; i++)
		if (names[i].quirk == quirk)
			return (names[i].name);
	return (NULL);
}

/*
 * The names of the quirks in a mask, space separated, for the sysctl and
 * for the boot line.  An empty mask gives an empty string.
 */
static __inline void
platform_quirk_flags_format(unsigned int flags, char *buf, size_t buflen)
{
	const struct platform_quirk_name *names;
	size_t count, i;

	if (buflen == 0)
		return;
	buf[0] = '\0';
	names = platform_quirk_name_table(&count);
	for (i = 0; i < count; i++) {
		if ((flags & names[i].quirk) == 0)
			continue;
		if (buf[0] != '\0')
			strlcat(buf, " ", buflen);
		strlcat(buf, names[i].name, buflen);
	}
}

/*
 * The value of the sysctl that shows the quirks: the names of the
 * quirks that are in effect, or "none" when the decision is made and no
 * quirk is in effect.  Before the decision there is nothing to show.
 */
static __inline void
platform_quirks_flags_value(unsigned int flags, int decided, char *buf,
    size_t buflen)
{

	if (buflen == 0)
		return;
	if (!decided) {
		strlcpy(buf, "undecided", buflen);
		return;
	}
	platform_quirk_flags_format(flags, buf, buflen);
	if (buf[0] == '\0')
		strlcpy(buf, "none", buflen);
}

/*
 * The quirks that are safety quirks.  A platform that cannot be told
 * apart is treated as needing all of them, because each of them keeps a
 * fault from happening.  The 32-bit ECAM configuration reads are not one
 * of them: they cost a device behind a switch, not a fault.
 */
#define	PQ_SAFETY_FLAGS	(PQ_PCIE_DEVICE_MAPPINGS | PQ_ALIGN_FIXUP)

#endif	/* _DEV_PLATFORM_QUIRKS_PQ_BITS_H_ */
