/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for when the quirks of the platform are decided: the decision
 * starts undecided, the first caller that needs it decides it, once, and
 * everybody else sees the whole decision.  The model is built from the same
 * helpers as the kernel (sys/dev/platform_quirks/); only the lookup of the
 * identity of the platform and the console are replaced by values.
 */

#include <sys/param.h>

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <sys/platform_quirks.h>

#include <atf-c.h>

#include "fixtures.h"

#include "decision_model.h"

/*
 * A decision that starts undecided and is made by the first caller that
 * asks for it, and by no other.
 */
ATF_TC_WITHOUT_HEAD(decided_on_first_use);
ATF_TC_BODY(decided_on_first_use, tc)
{
	struct model m;

	/* A device tree boot: nothing to wait for. */
	model_init(&m, 0, PQ_LOOKUP_ABSENT, 0, 0);
	ATF_CHECK(!DECIDED(&m));
	ATF_CHECK_EQ(m.publications, 0);
	ATF_CHECK_EQ(model_peek_flags(&m), PQ_QUIRK_NONE);
	/* Peeking does not decide. */
	ATF_CHECK(!DECIDED(&m));
	ATF_CHECK_EQ(m.publications, 0);

	ATF_CHECK_EQ(model_get_flags(&m), PQ_QUIRK_NONE);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.publications, 1);
	/* Asking again does not decide again. */
	ATF_CHECK_EQ(model_get_flags(&m), PQ_QUIRK_NONE);
	ATF_CHECK_EQ(model_get_flags(&m), PQ_QUIRK_NONE);
	ATF_CHECK_EQ(m.publications, 1);
}

/*
 * The quirks of a platform that was recognised, and of one that was not.
 */
ATF_TC_WITHOUT_HEAD(flags_of_matched_and_unmatched);
ATF_TC_BODY(flags_of_matched_and_unmatched, tc)
{
	struct model m;

	/* A platform of the registry. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_MATCHED);
	ATF_CHECK_STREQ(m.pq.name, FIXTURE_NAME);
	ATF_CHECK_STREQ(m.pq.reference, FIXTURE_REFERENCE);
	ATF_CHECK_EQ(m.pq.flags, FIXTURE_FLAGS);

	/* Another platform. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_NOT_MATCHED);
	ATF_CHECK_EQ(m.pq.name, NULL);
	ATF_CHECK_EQ(m.pq.flags, PQ_QUIRK_NONE);
}

/*
 * A table that cannot be read is not a platform that needs nothing: the
 * decision fails safe, and the reason says so.
 */
ATF_TC_WITHOUT_HEAD(fail_safe_on_unreadable_tables);
ATF_TC_BODY(fail_safe_on_unreadable_tables, tc)
{
	struct model m;

	/* The table exists but cannot be read. */
	model_init(&m, 1, PQ_LOOKUP_FAILED, 0, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_UNREADABLE);
	ATF_CHECK((m.pq.flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK((m.pq.flags & PQ_ALIGN_FIXUP) != 0);
	ATF_CHECK_STREQ(platform_reason_word(m.pq.reason),
	    "tables unreadable (fail safe)");

	/* An ACPI boot whose tables are not usable: the same. */
	model_init(&m, 1, PQ_LOOKUP_ABSENT, 0, 0);
	model_acpi_tables(&m, 0);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_UNREADABLE);
	ATF_CHECK((m.pq.flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK((m.pq.flags & PQ_ALIGN_FIXUP) != 0);
	/* Without usable tables there is nothing to look at. */
	ATF_CHECK_EQ(m.lookups, 0);
}

/*
 * An ACPI boot whose identity table is absent is not a platform that
 * needs nothing: the decision fails safe, and the reason says that the
 * table was absent, not that it was read and matched nothing.
 */
ATF_TC_WITHOUT_HEAD(fail_safe_on_absent_acpi_table);
ATF_TC_BODY(fail_safe_on_absent_acpi_table, tc)
{
	struct model m;

	model_init(&m, 1, PQ_LOOKUP_ABSENT, 0, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_ABSENT);
	ATF_CHECK((m.pq.flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK((m.pq.flags & PQ_ALIGN_FIXUP) != 0);
	ATF_CHECK_EQ(m.lookups, 1);
	ATF_CHECK_EQ(m.announced, 1);
	ATF_CHECK_STREQ(platform_reason_word(m.pq.reason),
	    "identity table absent (fail safe)");
}

/*
 * Every combination of boot kind and lookup result: the reason is the one
 * that goes with the case, and a platform that cannot be told apart never
 * comes out with no quirk at all.
 */
ATF_TC_WITHOUT_HEAD(all_decisions);
ATF_TC_BODY(all_decisions, tc)
{
	static const int lookups[] = { PQ_LOOKUP_ABSENT, PQ_LOOKUP_FAILED,
	    PQ_LOOKUP_FOUND };
	struct model m;
	int acpi, l;

	for (acpi = 0; acpi <= 1; acpi++)
	for (l = 0; l < 3; l++) {
		model_init(&m, acpi, lookups[l], 1, 0);
		if (acpi)
			model_acpi_tables(&m, 1);
		(void)model_get_flags(&m);
		ATF_REQUIRE_EQ(m.publications, 1);

		if (!acpi && lookups[l] == PQ_LOOKUP_FAILED) {
			/*
			 * The device tree could not be read: the platform
			 * cannot be told apart, so the decision fails safe.
			 */
			ATF_CHECK_EQ(m.pq.reason, PQ_REASON_UNREADABLE);
			ATF_CHECK((m.pq.flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
			ATF_CHECK((m.pq.flags & PQ_ALIGN_FIXUP) != 0);
		} else if (!acpi) {
			/* No ACPI: no row of the registry matches. */
			ATF_CHECK_EQ(m.pq.reason, PQ_REASON_NO_ACPI);
			ATF_CHECK_EQ(m.pq.flags, PQ_QUIRK_NONE);
		} else if (lookups[l] == PQ_LOOKUP_FAILED) {
			ATF_CHECK_EQ(m.pq.reason, PQ_REASON_UNREADABLE);
			ATF_CHECK((m.pq.flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
			ATF_CHECK((m.pq.flags & PQ_ALIGN_FIXUP) != 0);
		} else if (lookups[l] == PQ_LOOKUP_ABSENT) {
			/*
			 * An ACPI boot with no identity table cannot be told
			 * apart either: the decision fails safe.
			 */
			ATF_CHECK_EQ(m.pq.reason, PQ_REASON_ABSENT);
			ATF_CHECK(m.pq.flags & PQ_PCIE_DEVICE_MAPPINGS);
			ATF_CHECK(m.pq.flags & PQ_ALIGN_FIXUP);
		} else {
			ATF_CHECK_EQ(m.pq.reason, PQ_REASON_MATCHED);
			ATF_CHECK_EQ(m.pq.flags, FIXTURE_FLAGS);
		}
	}
}

/*
 * A boot without ACPI never reaches ACPICA, and never waits for a report.
 */
ATF_TC_WITHOUT_HEAD(fdt_makes_no_acpi_call);
ATF_TC_BODY(fdt_makes_no_acpi_call, tc)
{
	struct model m;

	ATF_CHECK(platform_can_decide(0, PQ_ACPI_UNKNOWN));
	ATF_CHECK(!platform_may_call_acpi(0, PQ_ACPI_UNKNOWN));
	ATF_CHECK(!platform_may_call_acpi(0, PQ_ACPI_TABLES));
	ATF_CHECK(!platform_may_call_acpi(0, PQ_ACPI_NONE));

	/* The decision is made before the root bus is configured. */
	model_init(&m, 0, PQ_LOOKUP_FOUND, 1, 0);
	platform_quirks_ensure(&m.pq);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_NO_ACPI);
	ATF_CHECK_EQ(m.pq.flags, PQ_QUIRK_NONE);
	/* A late report from the nexus changes nothing. */
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(m.publications, 1);
	ATF_CHECK_EQ(m.pq.flags, PQ_QUIRK_NONE);
}

/*
 * An ACPI boot waits for the nexus: an early caller decides nothing, and
 * reads the fail-safe answer; the decision made at the report is the one
 * everybody sees afterwards.
 */
ATF_TC_WITHOUT_HEAD(acpi_waits_for_the_tables);
ATF_TC_BODY(acpi_waits_for_the_tables, tc)
{
	struct model m;

	ATF_CHECK(!platform_can_decide(1, PQ_ACPI_UNKNOWN));
	ATF_CHECK(platform_can_decide(1, PQ_ACPI_TABLES));
	ATF_CHECK(platform_can_decide(1, PQ_ACPI_NONE));
	ATF_CHECK(platform_may_call_acpi(1, PQ_ACPI_TABLES));
	ATF_CHECK(!platform_may_call_acpi(1, PQ_ACPI_NONE));
	ATF_CHECK(!platform_may_call_acpi(1, PQ_ACPI_UNKNOWN));

	/*
	 * Not a platform of the registry, and only peeked before the report
	 * (the fault path): nothing is remembered, and the decision is the
	 * machine's.
	 */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0, 0);
	platform_quirks_ensure(&m.pq);	/* the early SYSINIT: cannot decide */
	ATF_CHECK(!DECIDED(&m));
	ATF_CHECK((model_peek_flags(&m) & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK((model_peek_flags(&m) & PQ_ALIGN_FIXUP) != 0);
	ATF_CHECK_EQ(m.publications, 0);
	ATF_CHECK_EQ(m.lookups, 0);
	/* What was decided, and nothing else. */
	ATF_CHECK_EQ(platform_quirks_decided_flags(&m.pq), PQ_QUIRK_NONE);
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_NOT_MATCHED);
	ATF_CHECK_EQ(m.pq.flags, PQ_QUIRK_NONE);
	ATF_CHECK_EQ(m.announced, 0);

	/*
	 * A platform of the registry: the decision is made at the report,
	 * before any device attaches.
	 */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.publications, 1);
	ATF_CHECK_EQ(m.lookups, 1);
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_MATCHED);
	ATF_CHECK_EQ(m.pq.flags, FIXTURE_FLAGS);
	ATF_CHECK_EQ(m.announced, 1);
	/* A second report is ignored. */
	model_acpi_tables(&m, 0);
	ATF_CHECK_EQ(m.publications, 1);
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_MATCHED);
}

static void *
first_use(void *arg)
{
	struct model *m = arg;
	unsigned int flags;
	int *seen;

	seen = malloc(sizeof(int));
	/* The report of the nexus, and the first use, at the same time. */
	model_acpi_tables(m, 1);
	flags = model_get_flags(m);
	/*
	 * The decision is complete when the call returns.  How many callers
	 * made it is counted after every caller has finished.
	 */
	if (!DECIDED(m))
		*seen = -2;
	else
		*seen = (int)flags;
	return (seen);
}

/*
 * Two or more CPUs asking for the first time: one decides, once, and the
 * others wait for the whole decision instead of seeing a part of it.
 *
 * The model is an ACPI boot whose tables cannot be read: the decision
 * fails safe, so the quirks in effect are the safety quirks, and every
 * caller sees them, whichever order the callers arrive in.
 */
ATF_TC_WITHOUT_HEAD(concurrent_first_use);
ATF_TC_BODY(concurrent_first_use, tc)
{
	enum { NT = 8, ROUNDS = 20 };
	pthread_t t[NT];
	struct model m;
	void *ret;
	int i, r;

	for (r = 0; r < ROUNDS; r++) {
		model_init(&m, 1, PQ_LOOKUP_FAILED, 0, 0);
		atomic_store(&m.jitter, 2000);
		for (i = 0; i < NT; i++)
			ATF_REQUIRE_EQ(pthread_create(&t[i], NULL, first_use,
			    &m), 0);
		for (i = 0; i < NT; i++) {
			ATF_REQUIRE_EQ(pthread_join(t[i], &ret), 0);
			ATF_CHECK((*(int *)ret & PQ_PCIE_DEVICE_MAPPINGS) != 0);
			ATF_CHECK((*(int *)ret & PQ_ALIGN_FIXUP) != 0);
			free(ret);
		}
		ATF_CHECK_EQ(m.publications, 1);
		ATF_CHECK_EQ(m.lookups, 1);
	}
}

/*
 * The word that guards the decision.  A fix that takes the provisional
 * answer sets EARLY in it; the decision sees it, or, if the decision
 * started first, the fix waits for the decision instead of taking the
 * provisional answer.
 */
ATF_TC_WITHOUT_HEAD(early_claim_is_seen_by_the_decision);
ATF_TC_BODY(early_claim_is_seen_by_the_decision, tc)
{
	struct model m;

	model_init(&m, 1, PQ_LOOKUP_FOUND, 0, 0);
	ATF_CHECK_EQ(platform_quirks_word(&m.pq), PQ_BOOT_NEW);
	ATF_CHECK_EQ(platform_quirks_take_provisional(&m.pq), 1);
	ATF_CHECK_EQ(platform_quirks_word(&m.pq), PQ_BOOT_NEW | PQ_BOOT_EARLY);
	/* Taking it again changes nothing. */
	ATF_CHECK_EQ(platform_quirks_take_provisional(&m.pq), 1);
	ATF_CHECK(!DECIDED(&m));
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.pq.early, 1);
	/* The safety quirks stay on, even for a platform that needs none. */
	ATF_CHECK((m.pq.flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK((m.pq.flags & PQ_ALIGN_FIXUP) != 0);
	/* Once decided, nobody takes the provisional answer. */
	ATF_CHECK_EQ(platform_quirks_take_provisional(&m.pq), 0);
	/*
	 * The answer that was kept is said: the boot line is printed, and
	 * the reason does not contradict the quirks that are in effect.
	 */
	ATF_CHECK_EQ(m.announced, 1);
	ATF_CHECK(strstr(platform_reason_word_for(m.pq.reason, m.pq.early),
	    "provisional") != NULL);
	ATF_CHECK(strstr(platform_reason_word_for(m.pq.reason, m.pq.early),
	    "not matched") != NULL);

	/* Without an early claim the decision is the machine's. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(m.announced, 0);
	ATF_CHECK_STREQ(platform_reason_word_for(m.pq.reason, m.pq.early),
	    "not matched");
	ATF_CHECK_EQ(m.pq.early, 0);
	ATF_CHECK_EQ(m.pq.flags, PQ_QUIRK_NONE);
	ATF_CHECK_EQ(platform_quirks_take_provisional(&m.pq), 0);
	ATF_CHECK_EQ(platform_quirks_word(&m.pq), PQ_BOOT_DONE);
}

static _Atomic int claim_returned;
static _Atomic int claim_result;

static void *
claim_thread(void *arg)
{
	struct model *m = arg;

	atomic_store_explicit(&claim_result,
	    platform_quirks_take_provisional(&m->pq), memory_order_relaxed);
	atomic_store_explicit(&claim_returned, 1, memory_order_release);
	return (NULL);
}

/*
 * A fix that arrives while the decision is being made does not take the
 * provisional answer: it waits for the decision, and uses it.
 */
ATF_TC_WITHOUT_HEAD(claim_while_deciding_waits);
ATF_TC_BODY(claim_while_deciding_waits, tc)
{
	struct model m;
	pthread_t t;

	model_init(&m, 1, PQ_LOOKUP_FOUND, 0, 0);
	/* The decision is in progress, past its look at the EARLY flag. */
	m.pq.once = PQ_BOOT_BUSY;
	atomic_store(&claim_returned, 0);
	atomic_store(&claim_result, -1);
	ATF_REQUIRE_EQ(pthread_create(&t, NULL, claim_thread, &m), 0);
	usleep(50000);
	ATF_CHECK_EQ(atomic_load_explicit(&claim_returned,
	    memory_order_acquire), 0);
	/* The decision is published. */
	m.pq.flags = PQ_QUIRK_NONE;
	m.pq.reason = PQ_REASON_NOT_MATCHED;
	__atomic_store_n(&m.pq.once, PQ_BOOT_DONE, __ATOMIC_RELEASE);
	ATF_REQUIRE_EQ(pthread_join(t, NULL), 0);
	ATF_CHECK_EQ(atomic_load(&claim_returned), 1);
	ATF_CHECK_EQ(atomic_load(&claim_result), 0);
	ATF_CHECK_EQ(platform_quirks_word(&m.pq), PQ_BOOT_DONE);
	ATF_CHECK_EQ(model_get_flags(&m), PQ_QUIRK_NONE);
}

/*
 * Looking at the quirks (the sysctl, the fault path) is not a fix asking
 * for them: it does not make the provisional answer stick.
 */
ATF_TC_WITHOUT_HEAD(looking_is_not_a_fix);
ATF_TC_BODY(looking_is_not_a_fix, tc)
{
	struct model m;

	model_init(&m, 1, PQ_LOOKUP_FOUND, 0, 0);
	ATF_CHECK((model_peek_flags(&m) & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK((model_peek_flags(&m) & PQ_ALIGN_FIXUP) != 0);
	ATF_CHECK_EQ(platform_quirks_decided_flags(&m.pq), PQ_QUIRK_NONE);
	ATF_CHECK_EQ(platform_quirks_word(&m.pq), PQ_BOOT_NEW);
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(m.pq.flags, PQ_QUIRK_NONE);
	ATF_CHECK_EQ(m.pq.early, 0);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, decided_on_first_use);
	ATF_TP_ADD_TC(tp, flags_of_matched_and_unmatched);
	ATF_TP_ADD_TC(tp, fail_safe_on_unreadable_tables);
	ATF_TP_ADD_TC(tp, fail_safe_on_absent_acpi_table);
	ATF_TP_ADD_TC(tp, all_decisions);
	ATF_TP_ADD_TC(tp, fdt_makes_no_acpi_call);
	ATF_TP_ADD_TC(tp, acpi_waits_for_the_tables);
	ATF_TP_ADD_TC(tp, concurrent_first_use);
	ATF_TP_ADD_TC(tp, early_claim_is_seen_by_the_decision);
	ATF_TP_ADD_TC(tp, claim_while_deciding_waits);
	ATF_TP_ADD_TC(tp, looking_is_not_a_fix);
	return (atf_no_error());
}
