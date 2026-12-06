/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The memory domain of the platform quirks: the forced device mappings and
 * the alignment fault fixup.  The words that their knobs take, the rules
 * that say which of them is in effect, and the device windows of the
 * platform.  The consumers are the linuxkpi mappings and the alignment
 * fault fixup of arm64; the rows of a platform that needs them are in the
 * directory of the platform (<processor>_memory.c).
 */

#ifndef	_DEV_PLATFORM_QUIRKS_DOMAIN_MEMORY_H_
#define	_DEV_PLATFORM_QUIRKS_DOMAIN_MEMORY_H_

#include <dev/platform_quirks/pq_bits.h>
#include <dev/platform_quirks/pq_decide.h>
#include <dev/platform_quirks/pq_words.h>

/*
 * The value tables of the knobs of the domain: one table per knob, so that
 * a knob that takes other words than another does not change what that
 * other knob takes.  The loader tunable, the sysctl and the tests read the
 * same table.
 */
#define	PLATFORM_PCIE_MAPPINGS_VALUES					\
	{ "auto",	PQ_VALUE_AUTO },				\
	{ "off",	PQ_VALUE_OFF },					\
	{ "on",	PQ_VALUE_ON },						\
	{ NULL,		PQ_VALUE_OFF }

#define	PLATFORM_ALIGN_FIXUP_VALUES					\
	{ "auto",	PQ_VALUE_AUTO },				\
	{ "off",	PQ_VALUE_OFF },					\
	{ "on",	PQ_VALUE_ON },						\
	{ NULL,		PQ_VALUE_OFF }

/*
 * The state of the knobs, in one place, so that the kernel and the tests
 * cannot disagree about it.  The setting and the flags are given as
 * arguments: the kernel passes the setting it has and the flags it has
 * read, the tests pass the ones of the case at hand.
 */

/*
 * Are the forced device mappings in effect?  Where the quirk of the
 * platform is in effect, or where the operator asked for them.
 */
static __inline int
platform_pcie_mappings_active_in(int setting, unsigned int flags)
{

	return (platform_knob_active(setting, flags, PQ_PCIE_DEVICE_MAPPINGS));
}

/*
 * Is the alignment fault fixup required?  Where the quirk of the platform
 * is in effect, or where the forced device mappings are in effect: a
 * mapping of Device memory takes an alignment fault on an unaligned
 * access, and the kernel cannot emulate that for a program.  A required
 * fixup is one that cannot be turned off.
 */
static __inline int
platform_align_fixup_required_in(unsigned int flags, int mappings_active)
{

	if ((flags & PQ_ALIGN_FIXUP) != 0)
		return (1);
	return (mappings_active);
}

/*
 * Is the alignment fault fixup in effect?  Where it is required, or where
 * the operator asked for it.  The fixup that is only asked for can be
 * turned off again; the required one cannot.
 */
static __inline int
platform_align_fixup_active_in(int setting, unsigned int flags,
    int mappings_active)
{

	if (platform_align_fixup_required_in(flags, mappings_active))
		return (1);
	return (setting == PQ_VALUE_ON);
}

/*
 * Are the forced device mappings of a platform in effect?  The state of
 * the registry, deciding it first if nobody has: the decision is made
 * before any device attaches, and a mapping that asks before the platform
 * is known takes the provisional answer, which is remembered, so that the
 * state does not change under a driver that has already mapped.
 */
static __inline int
platform_pcie_mappings_active_of(struct platform_quirks *pq, int setting)
{

	return (platform_pcie_mappings_active_in(setting,
	    platform_quirks_get_flags(pq)));
}

/*
 * The same question without deciding: for the fault path, which must not
 * wait, and for the state before the decision is made.
 */
static __inline int
platform_pcie_mappings_peek_of(struct platform_quirks *pq, int setting)
{

	return (platform_pcie_mappings_active_in(setting,
	    platform_quirks_peek_flags(pq)));
}

/* The value tables, as the kernel has them. */
extern const struct platform_value platform_pcie_mappings_values[];
extern const struct platform_value platform_align_fixup_values[];

#ifdef	_KERNEL
/*
 * Are the device mappings of the platform forced?  The knob of the forced
 * mappings is "auto", "on" or "off"; the platform wins, so that "off" is
 * refused where the platform needs them.
 */
int	platform_pcie_mappings_active(void);

/*
 * The forced device mappings as the decided flags make them: before the
 * decision there are none, and a decision that matched no platform leaves
 * them off.
 */
int	platform_pcie_mappings_active_from_decided_flags(void);

/*
 * The forced device mappings without deciding: for the fault path, which
 * must not wait.
 */
int	platform_pcie_mappings_peek(void);

/*
 * The device windows of the platform, without deciding and without
 * waiting: NULL stands for every range that is not RAM.  Safe from the
 * fault path.
 */
#if defined(__aarch64__)
const struct platform_window *platform_quirk_device_windows(size_t *count);
#else
/* An architecture without a registry has no windows: every range but RAM. */
static __inline const struct platform_window *
platform_quirk_device_windows(size_t *count)
{

	*count = 0;
	return (NULL);
}
#endif
#endif	/* _KERNEL */

#endif	/* _DEV_PLATFORM_QUIRKS_DOMAIN_MEMORY_H_ */
