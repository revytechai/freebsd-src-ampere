/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The decision, once: the state, the operations and the order of events.
 */

#ifndef	_DEV_PLATFORM_QUIRKS_PQ_DECIDE_H_
#define	_DEV_PLATFORM_QUIRKS_PQ_DECIDE_H_

#include <dev/platform_quirks/pq_registry.h>
#include <dev/platform_quirks/pq_message.h>

/*
 * Decide once.  The word that guards a decision is NEW (nobody has
 * started), BUSY (one caller is deciding) or DONE (the decision is
 * published), and may carry EARLY.  The caller that finds it NEW makes
 * the decision, which writes all of it (the flags, the name, the
 * reference and the reason), and only then publishes DONE with a release
 * store; every other caller waits for DONE, so that nobody can see part
 * of the decision.  A reader that sees DONE with an acquire load sees
 * all of it.  The decision must not ask for the decision itself, or it
 * would wait for itself.
 *
 * EARLY is set, with the same word, by a fix that had to be told the
 * provisional answer because the decision could not be made yet.  Setting
 * EARLY and starting the decision are both compare-and-swaps of this one
 * word, so either the decision starts after EARLY was set and sees it, or
 * it started first and the fix waits for the published decision instead
 * of taking the provisional answer.
 */
#define	PQ_BOOT_NEW		0
#define	PQ_BOOT_BUSY		1
#define	PQ_BOOT_DONE		2
#define	PQ_BOOT_EARLY		4

#ifdef	_KERNEL
#include <machine/cpu.h>
#define	PQ_SPINWAIT()	cpu_spinwait()
#else
#include <sched.h>
#define	PQ_SPINWAIT()	sched_yield()
#endif

/*
 * What the arm64 nexus has said about the ACPI tables, and what follows
 * from it.  The decision can be made without ACPI at any time (there is
 * nothing to look at), and with ACPI only once the nexus has said
 * whether the tables are usable.  ACPICA may be called only on an ACPI
 * boot with usable tables: on a device tree boot it was never initialised.
 * An ACPI boot whose tables are not usable cannot be told apart from a
 * platform that needs the safety quirks, and fails safe.
 */
enum platform_acpi_report {
	PQ_ACPI_UNKNOWN = 0,	/* the nexus has not said yet */
	PQ_ACPI_TABLES = 1,	/* the ACPI tables are usable */
	PQ_ACPI_NONE = 2	/* no usable ACPI tables */
};

static __inline int
platform_can_decide(int bus_is_acpi, u_int acpi_report)
{

	return (!bus_is_acpi || acpi_report != PQ_ACPI_UNKNOWN);
}

static __inline int
platform_may_call_acpi(int bus_is_acpi, u_int acpi_report)
{

	return (bus_is_acpi && acpi_report == PQ_ACPI_TABLES);
}

/*
 * The decision, as one object that the kernel and the tests both use.
 * The kernel supplies the operations that touch the system (the lookup
 * of the identity of the platform and the console); the order of events
 * is here.
 *
 * A caller that needs the answer and may wait (a fix) calls
 * platform_quirks_get_flags(): it decides, if it can and nobody has.  A
 * caller that must not wait (a fault path) calls a peek.  Before the
 * decision an ACPI boot reads as "the safety quirks are in effect": the
 * nexus has not yet said what the machine is, and the safe answer is the
 * one that a missed quirk cannot panic or corrupt.  Nothing can map a BAR
 * then (the nexus reports before any device below it attaches), so it
 * costs nothing; and should a fix ever ask in that window (through
 * platform_quirks_get_flags(), not a peek), the decision keeps the
 * safety quirks on, whatever the machine turns out to be, so that
 * nothing is left without them.  A boot without ACPI reads as "no quirk"
 * until the first decision, which is made before any device attaches.
 */
struct platform_quirks_ops {
	int	(*bus_is_acpi)(void *arg);
	/* PQ_LOOKUP_*: fills in the identity of the platform. */
	int	(*lookup)(void *arg, struct platform_identity *id);
	void	(*announce)(void *arg, const char *msg);
	/* After the decision has been published. */
	void	(*published)(void *arg);
	void	*arg;
};

struct platform_quirks {
	const struct platform_quirks_ops *ops;
	volatile u_int	once;		/* PQ_BOOT_*, maybe with _EARLY */
	volatile u_int	acpi_report;	/* PQ_ACPI_* */
	/* Written by the decision, read only after it is published. */
	int		early;		/* a fix took the provisional answer */
	unsigned int	flags;		/* the quirks in effect */
	int		reason;		/* PQ_REASON_* */
	const char	*name;		/* the name of the platform, or NULL */
	const char	*reference;	/* the references, or NULL */
	const char	*near_name;	/* a platform of its vendor, or NULL */
	/* The text that "reference" points to. */
	char		reference_text[PLATFORM_REFERENCE_SIZE];
	/* The device windows of the platform, or NULL: all but RAM. */
	const struct platform_window	*windows;
	size_t		nwindows;
};

static __inline u_int
platform_quirks_word(const struct platform_quirks *pq)
{

	return (__atomic_load_n(&pq->once, __ATOMIC_ACQUIRE));
}

static __inline int
platform_quirks_is_decided(const struct platform_quirks *pq)
{

	return ((platform_quirks_word(pq) & ~PQ_BOOT_EARLY) == PQ_BOOT_DONE);
}

static __inline void
platform_quirks_wait(const struct platform_quirks *pq)
{

	while (!platform_quirks_is_decided(pq))
		PQ_SPINWAIT();
}

/* The decision.  Runs once, in the caller that moved the word to BUSY. */
static __inline void
platform_quirks_decide(struct platform_quirks *pq)
{
	const struct platform_quirks_ops *ops = pq->ops;
	struct platform_identity id;
	struct platform_quirk_result result;
	unsigned int flags;
	int lookup, reason;

	memset(&id, 0, sizeof(id));
	memset(&result, 0, sizeof(result));
	lookup = PQ_LOOKUP_ABSENT;
	if (platform_may_call_acpi(ops->bus_is_acpi(ops->arg),
	    __atomic_load_n(&pq->acpi_report, __ATOMIC_ACQUIRE))) {
		/* The ACPI tables are usable: look at them. */
		lookup = ops->lookup(ops->arg, &id);
	} else if (!ops->bus_is_acpi(ops->arg)) {
		/* No ACPI: look at the device tree, and at nothing else. */
		lookup = ops->lookup(ops->arg, &id);
	} else {
		/*
		 * An ACPI boot whose tables are not usable: there is no way
		 * to tell what the machine is, so it fails safe, without
		 * calling ACPICA.
		 */
		lookup = PQ_LOOKUP_FAILED;
	}
	if (lookup == PQ_LOOKUP_FOUND)
		platform_quirk_lookup(&id, &result);
	flags = result.flags;
	if (lookup == PQ_LOOKUP_FAILED || (lookup == PQ_LOOKUP_ABSENT &&
	    ops->bus_is_acpi(ops->arg))) {
		/*
		 * The tables cannot be read, or an ACPI boot has none: the
		 * platform cannot be told apart, so every safety quirk is
		 * in effect.
		 */
		reason = (lookup == PQ_LOOKUP_FAILED) ? PQ_REASON_UNREADABLE :
		    PQ_REASON_ABSENT;
		flags |= PQ_SAFETY_FLAGS;
	} else if (result.matched) {
		reason = PQ_REASON_MATCHED;
	} else if (ops->bus_is_acpi(ops->arg)) {
		reason = PQ_REASON_NOT_MATCHED;
	} else {
		reason = PQ_REASON_NO_ACPI;
	}
	/*
	 * A fix that took the provisional answer keeps it: the safety
	 * quirks stay on, even where the machine turns out not to need
	 * them.  pq->early was set before the word became BUSY.
	 */
	if (pq->early != 0)
		flags |= PQ_SAFETY_FLAGS;
	pq->flags = flags;
	pq->reason = reason;
	pq->name = result.name;
	if (result.reference != NULL) {
		strlcpy(pq->reference_text, result.reference,
		    sizeof(pq->reference_text));
		pq->reference = pq->reference_text;
	} else {
		pq->reference = NULL;
	}
	pq->near_name = result.near_name;
	/*
	 * The windows are those of the row that matched.  A platform that
	 * was not told apart has none: every range that is not RAM.
	 */
	pq->windows = (lookup == PQ_LOOKUP_FOUND && result.matched) ?
	    result.windows : NULL;
	pq->nwindows = pq->windows != NULL ? result.nwindows : 0;
}

/*
 * Decide, if nobody has and it can be done now; if somebody is deciding,
 * wait for the published decision.
 */
static __inline void
platform_quirks_ensure(struct platform_quirks *pq)
{
	const struct platform_quirks_ops *ops = pq->ops;
	u_int w;

	w = platform_quirks_word(pq);
	if ((w & ~PQ_BOOT_EARLY) == PQ_BOOT_DONE)
		return;
	/* Somebody is deciding: wait for the decision, whatever else holds. */
	if ((w & ~PQ_BOOT_EARLY) == PQ_BOOT_BUSY) {
		platform_quirks_wait(pq);
		return;
	}
	if (!platform_can_decide(pq->ops->bus_is_acpi(pq->ops->arg),
	    __atomic_load_n(&pq->acpi_report, __ATOMIC_ACQUIRE)))
		return;
	while ((w & ~PQ_BOOT_EARLY) == PQ_BOOT_NEW) {
		if (__atomic_compare_exchange_n(&pq->once, &w,
		    PQ_BOOT_BUSY, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
			pq->early = (w & PQ_BOOT_EARLY) != 0;
			platform_quirks_decide(pq);
			__atomic_store_n(&pq->once, PQ_BOOT_DONE,
			    __ATOMIC_RELEASE);
			ops->published(ops->arg);
			return;
		}
	}
	platform_quirks_wait(pq);
}

/*
 * The arm64 nexus says whether the ACPI tables are usable, before any
 * device below it attaches.  The first report counts.
 */
static __inline void
platform_quirks_report(struct platform_quirks *pq, int usable)
{
	u_int expected = PQ_ACPI_UNKNOWN;

	(void)__atomic_compare_exchange_n(&pq->acpi_report, &expected,
	    usable ? PQ_ACPI_TABLES : PQ_ACPI_NONE, 0,
	    __ATOMIC_RELEASE, __ATOMIC_RELAXED);
	platform_quirks_ensure(pq);
}

/* What has been decided, and nothing else: no quirk before the decision. */
static __inline unsigned int
platform_quirks_decided_flags(const struct platform_quirks *pq)
{

	return (platform_quirks_is_decided(pq) ? pq->flags : PQ_QUIRK_NONE);
}

/*
 * The flags to act on without waiting.  Before the decision an ACPI
 * boot reads as the safety quirks, and a boot without ACPI as none.
 */
static __inline unsigned int
platform_quirks_peek_flags(const struct platform_quirks *pq)
{

	if (platform_quirks_is_decided(pq))
		return (pq->flags);
	return (pq->ops->bus_is_acpi(pq->ops->arg) ? PQ_SAFETY_FLAGS :
	    PQ_QUIRK_NONE);
}

/*
 * The device windows of the platform, without deciding and without
 * waiting: the windows of the row that matched, or NULL, which stands for
 * every range that is not RAM.  Before the decision nothing is known, so
 * the answer is the safe one.
 */
static __inline const struct platform_window *
platform_quirks_peek_windows(const struct platform_quirks *pq, size_t *count)
{

	if (platform_quirks_is_decided(pq) && pq->windows != NULL) {
		*count = pq->nwindows;
		return (pq->windows);
	}
	*count = 0;
	return (NULL);
}

/*
 * A fix that cannot yet be told the decision takes the provisional
 * answer and is remembered, in the word that guards the decision:
 * returns 1 then.  If the decision has been started or published in the
 * meantime the fix waits for it, and returns 0: it must use the decision.
 */
static __inline int
platform_quirks_take_provisional(struct platform_quirks *pq)
{
	u_int w;

	w = platform_quirks_word(pq);
	for (;;) {
		if ((w & ~PQ_BOOT_EARLY) != PQ_BOOT_NEW) {
			platform_quirks_wait(pq);
			return (0);
		}
		if ((w & PQ_BOOT_EARLY) != 0)
			return (1);
		if (__atomic_compare_exchange_n(&pq->once, &w,
		    w | PQ_BOOT_EARLY, 0, __ATOMIC_SEQ_CST,
		    __ATOMIC_RELAXED))
			return (1);
	}
}

/*
 * The flags, deciding them first if nobody has: what a fix asks for.  If
 * they still cannot be decided (an ACPI boot before the nexus has
 * reported), the fix gets the provisional answer, and that is remembered.
 */
static __inline unsigned int
platform_quirks_get_flags(struct platform_quirks *pq)
{

	platform_quirks_ensure(pq);
	if (!platform_quirks_is_decided(pq) &&
	    pq->ops->bus_is_acpi(pq->ops->arg))
		(void)platform_quirks_take_provisional(pq);
	return (platform_quirks_peek_flags(pq));
}

#ifdef	_KERNEL
/*
 * What the registry needs from outside: the architecture says how the
 * machine was booted and starts the decision, and the providers of the
 * identity read it from the tables.  Each provider returns PQ_LOOKUP_*.
 */
int	platform_quirks_md_bus_is_acpi(void);

/* The state of the decision of the kernel: the domains read it. */
extern struct platform_quirks platform_quirks_state;
int	platform_identity_acpi(struct platform_identity *id);
int	platform_identity_fdt(struct platform_identity *id);

/* The nexus reports the ACPI tables; the architecture starts a decision. */
void	platform_quirks_acpi_report(int usable);
void	platform_quirks_decide_now(void);
#endif	/* _KERNEL */

#endif	/* _DEV_PLATFORM_QUIRKS_PQ_DECIDE_H_ */
