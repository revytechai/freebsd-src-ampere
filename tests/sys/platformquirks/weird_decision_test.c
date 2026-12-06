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
 * against a sequential reference.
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

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_every_sequence_of_events);
	return (atf_no_error());
}
