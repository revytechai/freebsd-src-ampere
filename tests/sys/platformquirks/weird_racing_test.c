/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Adversarial tests for the decision, once, with many threads doing the
 * same at the same time, with random sequences and a lookup that takes a
 * random time, against what must hold whatever the order was: one decision,
 * published whole, seen whole, and the early claim never lost.
 */

#include <sys/param.h>

#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#include <sys/platform_quirks.h>

#include "fixtures.h"
#include "weird_common.h"

#include "weird_decision_model.h"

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
/* What the round was: the boot kind, the lookup and the kind of identity. */
struct round {
	u_int	acpi;
	int	lookup;
	u_int	kind;
};

/* Run the threads of one round to the end. */
static void
run_round(struct worker *w, struct model *m, const struct round *rd,
    uint64_t *salt)
{
	u_int t;

	model_init(m, (int)rd->acpi, rd->lookup, rd->kind == 1, rd->kind == 2);
	atomic_store(&m->jitter, weird_below(JITTER_US));
	atomic_store(&start_gate, 0);
	memset(w, 0, THREADS * sizeof(*w));
	for (t = 0; t < THREADS; t++) {
		w[t].m = m;
		w[t].ops = 1 + (int)weird_below(OPS_PER_THREAD);
		w[t].state = weird_seed_used + (++(*salt)) *
		    WEIRD_RNG_MULTIPLIER;
		ATF_REQUIRE_EQ(pthread_create(&w[t].thread, NULL, worker_run,
		    &w[t]), 0);
	}
	atomic_store(&start_gate, 1);
	for (t = 0; t < THREADS; t++)
		ATF_REQUIRE_EQ(pthread_join(w[t].thread, NULL), 0);
}

/* What the threads did, together. */
struct deeds {
	int	decider;	/* a thread that was allowed to decide did */
	int	claim;		/* a thread took the provisional answer */
	int	first_use;	/* a thread asked for the first time */
};

static void
sum_deeds(const struct worker *w, struct deeds *d)
{
	u_int t;

	memset(d, 0, sizeof(*d));
	for (t = 0; t < THREADS; t++) {
		d->decider |= w[t].decided_calls;
		d->claim |= w[t].claimed;
		d->first_use |= w[t].first_use;
	}
}

/* Nothing was decided: nothing could have decided. */
static void
check_undecided(const struct worker *w, const struct model *m,
    const struct round *rd, const struct deeds *d)
{
	u_int t;

	ATF_CHECK_EQ(atomic_load(&m->lookups), 0);
	for (t = 0; t < THREADS; t++)
		ATF_CHECK_EQ(w[t].ntuples, 0);
	if (rd->acpi)
		ATF_CHECK(m->pq.acpi_report == PQ_ACPI_UNKNOWN);
	else
		ATF_CHECK(!d->decider);
}

/* The decision is what the sequential reference says it must be. */
static void
check_decided(const struct model *m, const struct round *rd,
    const struct deeds *d)
{
	struct outcome o;

	reference_decide((int)rd->acpi, m->pq.acpi_report, rd->lookup,
	    rd->kind == 1, m->pq.early != 0, &o);
	ATF_CHECK_EQ(m->pq.flags, o.flags);
	ATF_CHECK_EQ(m->pq.reason, o.reason);
	ATF_CHECK_EQ(atomic_load(&m->lookups), o.looked);
	ATF_CHECK_EQ(m->pq.name != NULL, o.matched);
	ATF_CHECK_EQ(platform_quirks_word(&m->pq), PQ_BOOT_DONE);
	ATF_CHECK(d->decider);
	ATF_CHECK(!rd->acpi || m->pq.acpi_report != PQ_ACPI_UNKNOWN);
}

/* What one thread saw: a provisional answer, or the decision, whole. */
static void
check_witness(const struct worker *w, const struct model *m,
    unsigned int prov, int decided)
{
	u_int i;

	for (i = 0; i < (u_int)w->npeeks; i++)
		ATF_CHECK_MSG(w->peeks[i] == prov ||
		    (decided && w->peeks[i] == m->pq.flags),
		    "a look saw 0x%x", w->peeks[i]);
	for (i = 0; i < (u_int)w->ndecideds; i++)
		ATF_CHECK_MSG(w->decideds[i] == PQ_QUIRK_NONE ||
		    (decided && w->decideds[i] == m->pq.flags),
		    "decided flags saw 0x%x", w->decideds[i]);
	/* A decision that was seen was seen whole. */
	for (i = 0; i < (u_int)w->ntuples; i++) {
		ATF_CHECK_EQ(w->tuples_flags[i], m->pq.flags);
		ATF_CHECK_EQ(w->tuples_reason[i], m->pq.reason);
		ATF_CHECK_EQ(w->tuples_name[i], m->pq.name);
		ATF_CHECK_EQ(w->tuples_ref[i], m->pq.reference);
		ATF_CHECK_EQ(w->tuples_near[i], m->pq.near_name);
	}
}

/* The checks of one round, whatever the order of the threads was. */
static void
check_round(const struct worker *w, const struct model *m,
    const struct round *rd)
{
	struct deeds d;
	int decided;
	u_int t;

	decided = platform_quirks_is_decided(&m->pq);
	sum_deeds(w, &d);
	ATF_CHECK_EQ(atomic_load(&m->publications), decided);
	ATF_CHECK(atomic_load(&m->lookups) <= 1);
	ATF_CHECK(atomic_load(&m->announced) <= 1);
	if (!decided)
		check_undecided(w, m, rd, &d);
	else
		check_decided(m, rd, &d);
	/* A claim that said "provisional" was seen by the decision. */
	if (d.claim && decided)
		ATF_CHECK_MSG((m->pq.flags & PQ_SAFETY_FLAGS) ==
		    PQ_SAFETY_FLAGS && m->pq.early != 0, "a claim was lost: "
		    "flags 0x%x early %d", m->pq.flags, m->pq.early);
	/* Nobody claimed or asked: the word never had EARLY. */
	if (!d.first_use && decided)
		ATF_CHECK_EQ(m->pq.early, 0);
	for (t = 0; t < THREADS; t++)
		check_witness(&w[t], m, provisional((int)rd->acpi), decided);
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
	struct worker w[THREADS];
	struct model m;
	struct round rd;
	u_int round;
	uint64_t salt;

	weird_seed(20);
	alarm(WATCHDOG_SECONDS);
	salt = 0;
	for (rd.acpi = 0; rd.acpi < 2; rd.acpi++)
	for (rd.lookup = PQ_LOOKUP_ABSENT; rd.lookup <= PQ_LOOKUP_FOUND;
	    rd.lookup++)
	for (rd.kind = 0; rd.kind < 3; rd.kind++)
	for (round = 0; round < ROUNDS; round++) {
		run_round(w, &m, &rd, &salt);
		check_round(w, &m, &rd);
	}
	alarm(0);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_racing_threads);
	return (atf_no_error());
}
