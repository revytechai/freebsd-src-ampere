/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Adversarial tests for the decision, once: every sequence of the events
 * that can reach it (the nexus reporting that the tables are usable or not,
 * a fix asking for the flags, a fix taking the provisional answer, a look
 * that must not decide) on every boot kind and every result of the lookup,
 * against a sequential reference; and many threads doing the same, at the
 * same time, with random sequences and a lookup that takes a random time,
 * against what must hold whatever the order was: one decision, published
 * whole, seen whole, and the early claim never lost.
 */

#include <sys/param.h>

#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include <sys/platform_quirks.h>

#include "weird_common.h"

#define	THREADS			6
#define	ROUNDS			30
#define	OPS_PER_THREAD		6
#define	JITTER_US		400
#define	SEQUENCE_LENGTH		5
#define	NUMBER_OF_EVENTS	6
#define	WATCHDOG_SECONDS	120

/* What the sequences are made of. */
enum event {
	EV_REPORT_USABLE,	/* the nexus: the tables are usable */
	EV_REPORT_UNUSABLE,	/* the nexus: they are not */
	EV_GET_FLAGS,		/* a fix asks and may wait */
	EV_CLAIM,		/* a fix takes the provisional answer */
	EV_ENSURE,		/* the early SYSINIT */
	EV_PEEK			/* a look that must not decide */
};

struct model {
	struct platform_quirks		pq;
	struct platform_quirks_ops	ops;
	int		bus_is_acpi;
	int		lookup;
	int		matched;
	int		near_miss;
	atomic_int	lookups;
	atomic_int	publications;
	atomic_int	announced;
	atomic_uint	jitter;
};

static int
op_bus_is_acpi(void *arg)
{

	return (((struct model *)arg)->bus_is_acpi);
}

static int
op_lookup(void *arg, struct platform_identity *id)
{
	struct model *m = arg;
	unsigned int j;

	atomic_fetch_add(&m->lookups, 1);
	j = atomic_load(&m->jitter);
	if (j != 0)
		usleep(j);
	memset(id, 0, sizeof(*id));
	if (m->bus_is_acpi) {
		id->match.kind = PMK_ACPI_OEM;
		memcpy(id->match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
		if (m->matched || m->near_miss) {
			memcpy(id->match.oem_id, "Ampere",
			    PLATFORM_OEM_ID_SIZE);
			memcpy(id->match.oem_table_id, "Altra   ",
			    PLATFORM_OEM_TABLE_ID_SIZE);
			id->match.oem_revision = m->matched ? 1 : 2;
		} else {
			memcpy(id->match.oem_id, "MRVL  ",
			    PLATFORM_OEM_ID_SIZE);
			memcpy(id->match.oem_table_id, "CN9130  ",
			    PLATFORM_OEM_TABLE_ID_SIZE);
		}
	} else {
		id->match.kind = PMK_FDT_COMPAT;
		strlcpy(id->match.compatible, "acme,board",
		    sizeof(id->match.compatible));
		id->compatible_len = strlen(id->match.compatible) + 1;
	}
	return (m->lookup);
}

static void
op_announce(void *arg, const char *msg)
{

	(void)msg;
	atomic_fetch_add(&((struct model *)arg)->announced, 1);
}

static void
op_published(void *arg)
{
	struct model *m = arg;
	char buf[512];
	const char *msg;

	atomic_fetch_add(&m->publications, 1);
	msg = platform_quirks_boot_message(m->pq.reason, m->pq.name,
	    m->pq.flags, m->pq.reference, m->pq.near_name, m->pq.early,
	    buf, sizeof(buf));
	if (msg != NULL)
		m->ops.announce(m->ops.arg, msg);
}

static void
model_init(struct model *m, int acpi, int lookup, int matched, int near)
{

	memset(m, 0, sizeof(*m));
	m->bus_is_acpi = acpi;
	m->lookup = lookup;
	m->matched = matched;
	m->near_miss = near;
	m->ops.bus_is_acpi = op_bus_is_acpi;
	m->ops.lookup = op_lookup;
	m->ops.announce = op_announce;
	m->ops.published = op_published;
	m->ops.arg = m;
	m->pq.ops = &m->ops;
}

/* What a decision comes to: the reference, from the facts it depends on. */
struct outcome {
	unsigned int	flags;
	int		reason;
	int		matched;
	int		looked;		/* the lookup is made */
};

static void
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
		o->flags = PQ_ALTRA_32BIT_READS | PQ_ALTRA_MAPPINGS |
		    PQ_ALTRA_ALIGN_FIXUP;
	} else
		o->reason = acpi ? PQ_REASON_NOT_MATCHED : PQ_REASON_NO_ACPI;
	if (early)
		o->flags |= PQ_SAFETY_FLAGS;
}

static unsigned int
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

static void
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

static unsigned int
ref_peek(const struct ref_state *r)
{

	return (r->decided ? r->out.flags : provisional(r->acpi));
}

/* The result an event gives, in the reference. */
static unsigned int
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

static unsigned int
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

/*
 * Every sequence of up to five events, on every boot kind and every result
 * of the lookup, on a platform of the registry, a near miss and another:
 * what each event returns, the state after each event, the flags, the
 * reason, the number of lookups and of publications, and whether the early
 * claim was kept, are the reference's.
 */
ATF_TC_WITHOUT_HEAD(weird_every_sequence_of_events);
ATF_TC_BODY(weird_every_sequence_of_events, tc)
{
	static const int lookups[] = { PQ_LOOKUP_ABSENT, PQ_LOOKUP_FAILED,
	    PQ_LOOKUP_FOUND };
	struct model m;
	struct ref_state r;
	unsigned long code, c;
	u_int len, i, acpi, l, kind;
	enum event ev;
	unsigned int got, want;

	for (acpi = 0; acpi < 2; acpi++)
	for (l = 0; l < nitems(lookups); l++)
	for (kind = 0; kind < 3; kind++)
	for (len = 1; len <= SEQUENCE_LENGTH; len++) {
		unsigned long count = 1;

		for (i = 0; i < len; i++)
			count *= NUMBER_OF_EVENTS;
		for (code = 0; code < count; code++) {
			model_init(&m, (int)acpi, lookups[l], kind == 1,
			    kind == 2);
			memset(&r, 0, sizeof(r));
			r.acpi = (int)acpi;
			r.lookup = lookups[l];
			r.matched = kind == 1;
			c = code;
			for (i = 0; i < len; i++) {
				ev = (enum event)(c % NUMBER_OF_EVENTS);
				c /= NUMBER_OF_EVENTS;
				got = model_event(&m, ev);
				want = ref_event(&r, ev);
				ATF_REQUIRE_MSG(got == want, "acpi %u lookup "
				    "%d kind %u sequence %lu step %u event "
				    "%d: got %u, expected %u", acpi,
				    lookups[l], kind, code, i, ev, got, want);
				ATF_REQUIRE_EQ(platform_quirks_is_decided(
				    &m.pq), r.decided);
			}
			if (!r.decided) {
				ATF_CHECK_EQ(atomic_load(&m.publications), 0);
				ATF_CHECK_EQ(atomic_load(&m.lookups), 0);
				ATF_CHECK_EQ(platform_quirks_decided_flags(
				    &m.pq), PQ_QUIRK_NONE);
				continue;
			}
			ATF_CHECK_EQ(atomic_load(&m.publications), 1);
			ATF_CHECK_EQ(atomic_load(&m.lookups), r.out.looked);
			ATF_CHECK_EQ(m.pq.flags, r.out.flags);
			ATF_CHECK_EQ(m.pq.reason, r.out.reason);
			ATF_CHECK_EQ(m.pq.early != 0, r.early != 0);
			ATF_CHECK_EQ(platform_quirks_decided_flags(&m.pq),
			    r.out.flags);
			ATF_CHECK_EQ(platform_quirks_peek_flags(&m.pq),
			    r.out.flags);
			ATF_CHECK_EQ(m.pq.name != NULL, r.out.matched);
			/* After the decision nobody takes the provisional. */
			ATF_CHECK_EQ(platform_quirks_take_provisional(&m.pq),
			    0);
			ATF_CHECK_EQ(platform_quirks_word(&m.pq), PQ_BOOT_DONE);
			/* The line is said at most once, and only if due. */
			ATF_CHECK(atomic_load(&m.announced) <= 1);
		}
	}
}

/* One thread of the race. */
struct worker {
	struct model	*m;
	uint64_t	state;
	int		ops;
	int		claimed;	/* a claim returned 1 */
	int		decided_calls;	/* a call that can decide was made */
	int		first_use;	/* get_flags or claim: sets EARLY */
	unsigned int	peeks[OPS_PER_THREAD];
	int		npeeks;
	unsigned int	decideds[OPS_PER_THREAD];
	int		ndecideds;
	unsigned int	tuples_flags[OPS_PER_THREAD];
	int		tuples_reason[OPS_PER_THREAD];
	const char	*tuples_name[OPS_PER_THREAD];
	const char	*tuples_ref[OPS_PER_THREAD];
	const char	*tuples_near[OPS_PER_THREAD];
	int		ntuples;
	pthread_t	thread;
};

static atomic_int start_gate;

static void *
worker_run(void *arg)
{
	struct worker *w = arg;
	struct model *m = w->m;
	int i, ev;

	while (atomic_load(&start_gate) == 0)
		sched_yield();
	for (i = 0; i < w->ops; i++) {
		ev = (int)(weird_next_in(&w->state) % NUMBER_OF_EVENTS);
		switch (ev) {
		case EV_REPORT_USABLE:
			platform_quirks_report(&m->pq, 1);
			w->decided_calls = 1;
			break;
		case EV_REPORT_UNUSABLE:
			platform_quirks_report(&m->pq, 0);
			w->decided_calls = 1;
			break;
		case EV_ENSURE:
			platform_quirks_ensure(&m->pq);
			w->decided_calls = 1;
			break;
		case EV_CLAIM:
			if (platform_quirks_take_provisional(&m->pq))
				w->claimed = 1;
			w->first_use = 1;
			break;
		case EV_GET_FLAGS:
			(void)platform_quirks_get_flags(&m->pq);
			w->decided_calls = 1;
			w->first_use = 1;
			break;
		default:
			if (w->npeeks < OPS_PER_THREAD)
				w->peeks[w->npeeks++] =
				    platform_quirks_peek_flags(&m->pq);
			if (w->ndecideds < OPS_PER_THREAD)
				w->decideds[w->ndecideds++] =
				    platform_quirks_decided_flags(&m->pq);
			if (platform_quirks_is_decided(&m->pq) &&
			    w->ntuples < OPS_PER_THREAD) {
				w->tuples_flags[w->ntuples] = m->pq.flags;
				w->tuples_reason[w->ntuples] = m->pq.reason;
				w->tuples_name[w->ntuples] = m->pq.name;
				w->tuples_ref[w->ntuples] = m->pq.reference;
				w->tuples_near[w->ntuples] = m->pq.near_name;
				w->ntuples++;
			}
			break;
		}
	}
	return (NULL);
}

/*
 * Many threads, random sequences, a lookup of a random duration.  Whatever
 * the order was: at most one lookup and one publication, and exactly one
 * of each where the decision can be made and somebody asked; every thread
 * that looked saw the provisional answer or the whole decision; a claim
 * that returned "provisional" was seen by the decision, so that its safety
 * quirks stay on; a decision that nobody asked for was not made.
 */
ATF_TC_WITHOUT_HEAD(weird_racing_threads);
ATF_TC_BODY(weird_racing_threads, tc)
{
	static const int lookups[] = { PQ_LOOKUP_ABSENT, PQ_LOOKUP_FAILED,
	    PQ_LOOKUP_FOUND };
	struct worker w[THREADS];
	struct model m;
	struct outcome o;
	unsigned int prov;
	u_int round, t, i, acpi, l, kind;
	int any_decider, any_claim, any_first_use, decided;
	uint64_t salt;

	weird_seed(20);
	alarm(WATCHDOG_SECONDS);
	salt = 0;
	for (acpi = 0; acpi < 2; acpi++)
	for (l = 0; l < nitems(lookups); l++)
	for (kind = 0; kind < 3; kind++)
	for (round = 0; round < ROUNDS; round++) {
		model_init(&m, (int)acpi, lookups[l], kind == 1, kind == 2);
		atomic_store(&m.jitter, weird_below(JITTER_US));
		atomic_store(&start_gate, 0);
		memset(w, 0, sizeof(w));
		for (t = 0; t < THREADS; t++) {
			w[t].m = &m;
			w[t].ops = 1 + (int)weird_below(OPS_PER_THREAD);
			w[t].state = weird_seed_used + (++salt) *
			    WEIRD_RNG_MULTIPLIER;
			ATF_REQUIRE_EQ(pthread_create(&w[t].thread, NULL,
			    worker_run, &w[t]), 0);
		}
		atomic_store(&start_gate, 1);
		for (t = 0; t < THREADS; t++)
			ATF_REQUIRE_EQ(pthread_join(w[t].thread, NULL), 0);

		decided = platform_quirks_is_decided(&m.pq);
		any_decider = any_claim = any_first_use = 0;
		for (t = 0; t < THREADS; t++) {
			any_decider |= w[t].decided_calls;
			any_claim |= w[t].claimed;
			any_first_use |= w[t].first_use;
		}
		ATF_CHECK_EQ(atomic_load(&m.publications), decided);
		ATF_CHECK(atomic_load(&m.lookups) <= 1);
		ATF_CHECK(atomic_load(&m.announced) <= 1);
		prov = provisional((int)acpi);
		if (!decided) {
			/* Nothing was decided: nothing could have decided. */
			ATF_CHECK_EQ(atomic_load(&m.lookups), 0);
			for (t = 0; t < THREADS; t++)
				ATF_CHECK_EQ(w[t].ntuples, 0);
			if (acpi)
				ATF_CHECK(m.pq.acpi_report == PQ_ACPI_UNKNOWN);
			else
				ATF_CHECK(!any_decider);
		} else {
			reference_decide((int)acpi, m.pq.acpi_report,
			    lookups[l], kind == 1, m.pq.early != 0, &o);
			ATF_CHECK_EQ(m.pq.flags, o.flags);
			ATF_CHECK_EQ(m.pq.reason, o.reason);
			ATF_CHECK_EQ(atomic_load(&m.lookups), o.looked);
			ATF_CHECK_EQ(m.pq.name != NULL, o.matched);
			ATF_CHECK_EQ(platform_quirks_word(&m.pq), PQ_BOOT_DONE);
			ATF_CHECK(any_decider);
			ATF_CHECK(!acpi || m.pq.acpi_report != PQ_ACPI_UNKNOWN);
		}
		/* A claim that said "provisional" was seen by the decision. */
		if (any_claim && decided)
			ATF_CHECK_MSG((m.pq.flags & PQ_SAFETY_FLAGS) ==
			    PQ_SAFETY_FLAGS && m.pq.early != 0, "a claim "
			    "was lost: flags 0x%x early %d", m.pq.flags,
			    m.pq.early);
		/* Nobody claimed or asked: the word never had EARLY. */
		if (!any_first_use && decided)
			ATF_CHECK_EQ(m.pq.early, 0);
		for (t = 0; t < THREADS; t++) {
			for (i = 0; i < (u_int)w[t].npeeks; i++)
				ATF_CHECK_MSG(w[t].peeks[i] == prov ||
				    (decided && w[t].peeks[i] == m.pq.flags),
				    "a look saw 0x%x", w[t].peeks[i]);
			for (i = 0; i < (u_int)w[t].ndecideds; i++)
				ATF_CHECK_MSG(w[t].decideds[i] ==
				    PQ_QUIRK_NONE || (decided &&
				    w[t].decideds[i] == m.pq.flags),
				    "decided flags saw 0x%x",
				    w[t].decideds[i]);
			/* A decision that was seen was seen whole. */
			for (i = 0; i < (u_int)w[t].ntuples; i++) {
				ATF_CHECK_EQ(w[t].tuples_flags[i], m.pq.flags);
				ATF_CHECK_EQ(w[t].tuples_reason[i],
				    m.pq.reason);
				ATF_CHECK_EQ(w[t].tuples_name[i], m.pq.name);
				ATF_CHECK_EQ(w[t].tuples_ref[i], m.pq.reference);
				ATF_CHECK_EQ(w[t].tuples_near[i],
				    m.pq.near_name);
			}
		}
	}
	alarm(0);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_every_sequence_of_events);
	ATF_TP_ADD_TC(tp, weird_racing_threads);

	return (atf_no_error());
}
