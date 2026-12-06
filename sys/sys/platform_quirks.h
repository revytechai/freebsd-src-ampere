/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The platform quirk registry.
 *
 * A platform can need the kernel to do something other than what it does
 * everywhere else: read the PCIe configuration space in another width,
 * map the device windows with another memory attribute, emulate the
 * alignment faults that its memory takes.  Such a platform is registered:
 * its identity says how it is recognised and what it is called, and its
 * rows of quirks say which quirks it needs and the reference that says so.
 *
 * The registry is generic.  A fix asks for a quirk by name and never for
 * a platform, so that a correction on another system is one more
 * directory of a platform and no change to the fix.  The framework is in
 * <dev/platform_quirks/>; each platform has a directory of its own.
 *
 * The decision, once.
 *
 *  - The platform is recognised before any device below the root bus
 *    attaches: on an ACPI boot when the arm64 nexus reports that the
 *    ACPI tables are usable, and on a boot without ACPI (a device tree
 *    boot) by a SYSINIT before the root bus is configured.  ACPICA is
 *    never called on a boot without ACPI.
 *  - The decision is made once.  The first caller that needs the answer
 *    makes it; every other caller waits for it, so that two CPUs cannot
 *    decide twice, or see half of a decision.
 *  - A platform that cannot be told apart is not a platform that needs
 *    nothing: when the tables exist but cannot be read, the decision
 *    fails safe and the safety quirks are in effect.  The reason says so.
 *
 * The matcher, the lookup and the rules are pure functions, so that they
 * can be tested from userland.
 */

#ifndef	_SYS_PLATFORM_QUIRKS_H_
#define	_SYS_PLATFORM_QUIRKS_H_

#include <sys/types.h>
#include <sys/errno.h>
#include <sys/sysctl.h>

#include <dev/platform_quirks/pq_bits.h>
#include <dev/platform_quirks/pq_match.h>
#include <dev/platform_quirks/pq_registry.h>
#include <dev/platform_quirks/pq_message.h>
#include <dev/platform_quirks/pq_decide.h>
#include <dev/platform_quirks/pq_words.h>
#include <dev/platform_quirks/domain_memory.h>

#ifdef	_KERNEL
/*
 * Is the quirk in effect?  platform_quirk_enabled() decides the quirks
 * of the platform first if nobody has, and waits for the decision if
 * somebody else is making it: it may block, and must not be called from
 * a fault or an interrupt context.  Before the decision an ACPI boot
 * reads as the safety quirks in effect (see struct platform_quirks) and a
 * boot without ACPI as none.
 *
 * platform_quirk_peek_enabled() is the same question without deciding
 * and without waiting: it is safe from any context, including a fault.
 */
#if defined(__aarch64__)
int	platform_quirk_enabled(unsigned int quirk);
int	platform_quirk_peek_enabled(unsigned int quirk);
unsigned int platform_quirk_flags(void);
const char *platform_quirk_platform_name(void);
const char *platform_quirk_reference(void);
const char *platform_quirk_reason(void);
unsigned int platform_quirk_decided_flags(void);
#else
/*
 * An architecture without a registry has no quirk in effect: the shared
 * drivers ask the same way and are told that there is none.
 */
static __inline int
platform_quirk_enabled(unsigned int quirk __unused)
{

	return (0);
}

static __inline int
platform_quirk_peek_enabled(unsigned int quirk __unused)
{

	return (0);
}

static __inline unsigned int
platform_quirk_flags(void)
{

	return (PQ_QUIRK_NONE);
}

static __inline const char *
platform_quirk_platform_name(void)
{

	return (NULL);
}

static __inline const char *
platform_quirk_reference(void)
{

	return (NULL);
}

static __inline const char *
platform_quirk_reason(void)
{

	return (platform_reason_word(PQ_REASON_NOT_MATCHED));
}
#endif

/*
 * The arm64 nexus calls this once the ACPI tables are usable (or known
 * not to be), before any device below it attaches.  The first report
 * counts.
 */
#if defined(__aarch64__)
void	platform_quirks_acpi_tables(int usable);
#else
static __inline void
platform_quirks_acpi_tables(int usable __unused)
{
}
#endif

#endif	/* _KERNEL */

#endif	/* _SYS_PLATFORM_QUIRKS_H_ */
