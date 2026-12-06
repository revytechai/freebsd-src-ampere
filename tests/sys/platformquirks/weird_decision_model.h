/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the weird tests of the decision share: the model of the decision, its
 * operations, and the sequential reference that tells what the decision must
 * be.
 */

#ifndef	_WEIRD_DECISION_MODEL_H_
#define	_WEIRD_DECISION_MODEL_H_

#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include <sys/platform_quirks.h>

#include "decision_model.h"
#include "fixtures.h"
#include "weird_common.h"

#define	WATCHDOG_SECONDS	120
#define	THREADS	6
#define	SEQUENCE_LENGTH	5
#define	ROUNDS	30
#define	OPS_PER_THREAD	6
#define	NUMBER_OF_EVENTS	6
#define	JITTER_US	400

/* What the sequences are made of. */
enum event {
	EV_REPORT_USABLE,	/* the nexus: the tables are usable */
	EV_REPORT_UNUSABLE,	/* the nexus: they are not */
	EV_GET_FLAGS,		/* a fix asks and may wait */
	EV_CLAIM,		/* a fix takes the provisional answer */
	EV_ENSURE,		/* the early SYSINIT */
	EV_PEEK			/* a look that must not decide */
};

/* What a decision comes to: the reference, from the facts it depends on. */
struct outcome {
	unsigned int	flags;
	int		reason;
	int		matched;
	int		looked;		/* the lookup is made */
};

static __inline void
reference_decide(int acpi, u_int report, int lookup, int matched, int early,
    struct outcome *o)
{
	int may_look;

	o->matched = 0;
	may_look = acpi ? report == PQ_ACPI_TABLES : 1;
	o->looked = may_look;
	o->flags = PQ_QUIRK_NONE;
	if (acpi && report == PQ_ACPI_NONE) {
		o->reason = PQ_REASON_UNREADABLE;
		o->flags = PQ_SAFETY_FLAGS;
	} else if (lookup == PQ_LOOKUP_FAILED) {
		o->reason = PQ_REASON_UNREADABLE;
		o->flags = PQ_SAFETY_FLAGS;
	} else if (lookup == PQ_LOOKUP_ABSENT) {
		o->reason = acpi ? PQ_REASON_ABSENT : PQ_REASON_NO_ACPI;
		if (acpi)
			o->flags = PQ_SAFETY_FLAGS;
	} else if (acpi && matched) {
		o->reason = PQ_REASON_MATCHED;
		o->matched = 1;
		o->flags = FIXTURE_FLAGS;
	} else
		o->reason = acpi ? PQ_REASON_NOT_MATCHED : PQ_REASON_NO_ACPI;
	if (early)
		o->flags |= PQ_SAFETY_FLAGS;
}

static __inline unsigned int
provisional(int acpi)
{

	return (acpi ? PQ_SAFETY_FLAGS : PQ_QUIRK_NONE);
}

/*
 * The sequential reference: the state of the decision as the header
 * describes it, one event at a time.
 */
struct ref_state {
	int	acpi;
	u_int	report;		/* PQ_ACPI_* */
	int	early;		/* EARLY is in the word */
	int	decided;
	struct outcome	out;
	int	lookup;
	int	matched;
};

static __inline void
ref_ensure(struct ref_state *r)
{

	if (r->decided)
		return;
	if (r->acpi && r->report == PQ_ACPI_UNKNOWN)
		return;
	reference_decide(r->acpi, r->report, r->lookup, r->matched,
	    r->early, &r->out);
	r->decided = 1;
}

static __inline unsigned int
ref_peek(const struct ref_state *r)
{

	return (r->decided ? r->out.flags : provisional(r->acpi));
}

/* The result an event gives, in the reference. */
static __inline unsigned int
ref_event(struct ref_state *r, enum event ev)
{

	switch (ev) {
	case EV_REPORT_USABLE:
	case EV_REPORT_UNUSABLE:
		if (r->report == PQ_ACPI_UNKNOWN)
			r->report = ev == EV_REPORT_USABLE ? PQ_ACPI_TABLES :
			    PQ_ACPI_NONE;
		ref_ensure(r);
		return (0);
	case EV_ENSURE:
		ref_ensure(r);
		return (0);
	case EV_CLAIM:
		if (r->decided)
			return (0);
		r->early = 1;
		return (1);
	case EV_GET_FLAGS:
		ref_ensure(r);
		if (!r->decided && r->acpi)
			r->early = 1;
		return (ref_peek(r));
	case EV_PEEK:
		return (ref_peek(r));
	}
	return (0);
}

static __inline unsigned int
model_event(struct model *m, enum event ev)
{

	switch (ev) {
	case EV_REPORT_USABLE:
		platform_quirks_report(&m->pq, 1);
		return (0);
	case EV_REPORT_UNUSABLE:
		platform_quirks_report(&m->pq, 0);
		return (0);
	case EV_ENSURE:
		platform_quirks_ensure(&m->pq);
		return (0);
	case EV_CLAIM:
		return ((unsigned int)platform_quirks_take_provisional(
		    &m->pq));
	case EV_GET_FLAGS:
		return (platform_quirks_get_flags(&m->pq));
	case EV_PEEK:
		return (platform_quirks_peek_flags(&m->pq));
	}
	return (0);
}

#endif	/* _WEIRD_DECISION_MODEL_H_ */
