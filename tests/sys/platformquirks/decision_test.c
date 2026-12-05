/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for when the quirks of the platform are decided: the decision
 * starts undecided, the first caller that needs it decides it, once, and
 * everybody else sees the whole decision.  The model below is built from
 * the same helpers as the kernel (sys/arm64/arm64/platform_quirks.c); only
 * the lookup of the identity of the platform and the console are replaced
 * by values.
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

/*
 * The decision object of the kernel (struct platform_quirks), with the
 * system operations replaced by values and counters.
 */
struct model {
	struct platform_quirks		pq;
	struct platform_quirks_ops	ops;
	int		bus_is_acpi;
	int		lookup;		/* what the lookup finds */
	int		matched;	/* whether the identity matches a row */
	int		near_miss;	/* the identity is a row's vendor's */
	int		publications;	/* decisions published */
	int		lookups;	/* lookups that were made */
	int		published;	/* the decision was published */
	int		announced;	/* boot lines printed */
	useconds_t	delay;		/* time spent inside the decision */
};

static int
op_bus_is_acpi(void *arg)
{

	return (((struct model *)arg)->bus_is_acpi);
}

/*
 * The identity of the platform.  On an ACPI boot it is the header of the
 * MCFG table; without ACPI it is the "compatible" property of the device
 * tree, which no row of the registry matches.
 */
static int
op_lookup(void *arg, struct platform_identity *id)
{
	struct model *m = arg;

	m->lookups++;
	if (m->delay != 0)
		usleep(m->delay);
	memset(id, 0, sizeof(*id));
	if (m->bus_is_acpi) {
		id->match.kind = PMK_ACPI_OEM;
		memcpy(id->match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
		if (m->matched || m->near_miss) {
			memcpy(id->match.oem_id, "Ampere",
			    PLATFORM_OEM_ID_SIZE);
			memcpy(id->match.oem_table_id, "Altra   ",
			    PLATFORM_OEM_TABLE_ID_SIZE);
			/* A revision that no row has is a near miss. */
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
	((struct model *)arg)->announced++;
}

static void
op_published(void *arg)
{
	struct model *m = arg;
	char buf[512];
	const char *msg;

	m->published++;
	m->publications++;
	/* As the kernel does: a line only when there is something to say. */
	msg = platform_quirks_boot_message(m->pq.reason, m->pq.name,
	    m->pq.flags, m->pq.reference, m->pq.near_name, m->pq.early, buf,
	    sizeof(buf));
	if (msg != NULL)
		m->ops.announce(m->ops.arg, msg);
}

static void
model_init(struct model *m, int bus_is_acpi, int lookup, int matched)
{

	memset(m, 0, sizeof(*m));
	m->bus_is_acpi = bus_is_acpi;
	m->lookup = lookup;
	m->matched = matched;
	m->ops.bus_is_acpi = op_bus_is_acpi;
	m->ops.lookup = op_lookup;
	m->ops.announce = op_announce;
	m->ops.published = op_published;
	m->ops.arg = m;
	m->pq.ops = &m->ops;
}

#define	DECIDED(m)	platform_quirks_is_decided(&(m)->pq)

/* The flags, deciding first if nobody has. */
static unsigned int
model_get_flags(struct model *m)
{

	return (platform_quirks_get_flags(&m->pq));
}

/* The flags, without deciding. */
static unsigned int
model_peek_flags(struct model *m)
{

	return (platform_quirks_peek_flags(&m->pq));
}

/* The report of the arm64 nexus. */
static void
model_acpi_tables(struct model *m, int usable)
{

	platform_quirks_report(&m->pq, usable);
}

/*
 * A decision that starts undecided and is made by the first caller that
 * asks for it, and by no other.
 */
ATF_TC_WITHOUT_HEAD(decided_on_first_use);
ATF_TC_BODY(decided_on_first_use, tc)
{
	struct model m;

	/* A device tree boot: nothing to wait for. */
	model_init(&m, 0, PQ_LOOKUP_ABSENT, 0);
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
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_MATCHED);
	ATF_CHECK_STREQ(m.pq.name, "Ampere Altra");
	ATF_CHECK_STREQ(m.pq.reference, "Ampere Altra erratum 82288 (PCIE_65)");
	ATF_CHECK_EQ(m.pq.flags, PQ_ALTRA_32BIT_READS | PQ_ALTRA_MAPPINGS |
	    PQ_ALTRA_ALIGN_FIXUP);

	/* Another platform. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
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
	model_init(&m, 1, PQ_LOOKUP_FAILED, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_UNREADABLE);
	ATF_CHECK((m.pq.flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK((m.pq.flags & PQ_ALIGN_FIXUP) != 0);
	ATF_CHECK_STREQ(platform_reason_word(m.pq.reason),
	    "tables unreadable (fail safe)");

	/* An ACPI boot whose tables are not usable: the same. */
	model_init(&m, 1, PQ_LOOKUP_ABSENT, 0);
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

	model_init(&m, 1, PQ_LOOKUP_ABSENT, 0);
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
		model_init(&m, acpi, lookups[l], 1);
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
			ATF_CHECK_EQ(m.pq.flags, PQ_ALTRA_32BIT_READS |
			    PQ_ALTRA_MAPPINGS | PQ_ALTRA_ALIGN_FIXUP);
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
	model_init(&m, 0, PQ_LOOKUP_FOUND, 1);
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
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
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
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.publications, 1);
	ATF_CHECK_EQ(m.lookups, 1);
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_MATCHED);
	ATF_CHECK_EQ(m.pq.flags, PQ_ALTRA_32BIT_READS | PQ_ALTRA_MAPPINGS |
	    PQ_ALTRA_ALIGN_FIXUP);
	ATF_CHECK_EQ(m.published, 1);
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
		model_init(&m, 1, PQ_LOOKUP_FAILED, 0);
		m.delay = 2000;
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

	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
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
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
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

	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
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

	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	ATF_CHECK((model_peek_flags(&m) & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK((model_peek_flags(&m) & PQ_ALIGN_FIXUP) != 0);
	ATF_CHECK_EQ(platform_quirks_decided_flags(&m.pq), PQ_QUIRK_NONE);
	ATF_CHECK_EQ(platform_quirks_word(&m.pq), PQ_BOOT_NEW);
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(m.pq.flags, PQ_QUIRK_NONE);
	ATF_CHECK_EQ(m.pq.early, 0);
}

/*
 * The line the kernel prints at boot: a platform that was recognised says
 * what it is and which quirks are in effect; a platform that was read and
 * matched nothing says nothing.
 */
ATF_TC_WITHOUT_HEAD(boot_message);
ATF_TC_BODY(boot_message, tc)
{
	char buf[512];
	const char *msg;

	msg = platform_quirks_boot_message(PQ_REASON_MATCHED, "Ampere Altra",
	    PQ_PCIE_ECAM_32BIT_READS | PQ_PCIE_DEVICE_MAPPINGS |
	    PQ_ALIGN_FIXUP, "Ampere Altra erratum 82288 (PCIE_65)", NULL, 0, buf,
	    sizeof(buf));
	ATF_CHECK(msg != NULL);
	ATF_CHECK_STREQ(msg, "platform: Ampere Altra: pcie_ecam_32bit_reads "
	    "pcie_device_mappings align_fixup (Ampere Altra erratum 82288 "
	    "(PCIE_65))");

	/* A platform that was read and matched nothing says nothing. */
	msg = platform_quirks_boot_message(PQ_REASON_NOT_MATCHED, NULL,
	    PQ_QUIRK_NONE, NULL, NULL, 0, buf, sizeof(buf));
	ATF_CHECK_EQ(msg, NULL);

	/* A platform that cannot be told apart says that it is safe. */
	msg = platform_quirks_boot_message(PQ_REASON_UNREADABLE, NULL,
	    PQ_SAFETY_FLAGS, NULL, NULL, 0, buf, sizeof(buf));
	ATF_CHECK(msg != NULL);
	ATF_CHECK_STREQ(msg, "platform: unidentified: pcie_device_mappings "
	    "align_fixup in effect, to be safe; check the firmware tables, "
	    "and see platform_quirks(4)");
}

/*
 * The line of the platform of the registry: the quirks of the row are
 * named, and there is no gap in the line.
 */
ATF_TC_WITHOUT_HEAD(boot_message_of_the_registry);
ATF_TC_BODY(boot_message_of_the_registry, tc)
{
	struct platform_quirk_result r;
	struct platform_identity id;
	char buf[512];
	const char *msg;

	memset(&id, 0, sizeof(id));
	id.match.kind = PMK_ACPI_OEM;
	memcpy(id.match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	memcpy(id.match.oem_id, "Ampere", PLATFORM_OEM_ID_SIZE);
	memcpy(id.match.oem_table_id, "Altra   ", PLATFORM_OEM_TABLE_ID_SIZE);
	id.match.oem_revision = 1;
	platform_quirk_lookup(&id, &r);
	ATF_REQUIRE_EQ(r.matched, 1);
	msg = platform_quirks_boot_message(PQ_REASON_MATCHED, r.name, r.flags,
	    r.reference, r.near_name, 0, buf, sizeof(buf));
	ATF_CHECK(msg != NULL);
	/* No gap in the line. */
	ATF_CHECK(strstr(msg, ":  (") == NULL);
	ATF_CHECK(strstr(msg, "platform: Ampere Altra: ") == msg);
	/* The reference is there, and the quirks are named. */
	ATF_CHECK(strstr(msg, "Ampere Altra erratum 82288 (PCIE_65)") !=
	    NULL);
}

/*
 * A platform of a vendor the registry has a row for, whose row did not
 * match, says so: the firmware is a near miss, and the line says where to
 * look.  A platform of another vendor says nothing.
 */
ATF_TC_WITHOUT_HEAD(boot_message_of_a_near_miss);
ATF_TC_BODY(boot_message_of_a_near_miss, tc)
{
	struct model m;
	char buf[512];
	const char *msg;

	/* Through the decision: the line is announced. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	m.near_miss = 1;
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_NOT_MATCHED);
	ATF_CHECK_EQ(m.pq.flags, PQ_QUIRK_NONE);
	ATF_REQUIRE(m.pq.near_name != NULL);
	ATF_CHECK_STREQ(m.pq.near_name, "Ampere Altra");
	ATF_CHECK_EQ(m.announced, 1);

	/* The words of the line. */
	msg = platform_quirks_boot_message(PQ_REASON_NOT_MATCHED, NULL,
	    PQ_QUIRK_NONE, NULL, "Ampere Altra", 0, buf, sizeof(buf));
	ATF_REQUIRE(msg != NULL);
	ATF_CHECK_STREQ(msg, "platform: firmware of Ampere Altra not in the "
	    "registry: no quirk in effect; check the firmware tables and "
	    "hw.platform.reason, and see platform_quirks(4)");

	/* A platform of another vendor says nothing. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(m.pq.near_name, NULL);
	ATF_CHECK_EQ(m.announced, 0);
}

/*
 * A platform whose row carries no quirk yet is still recognised, and the
 * line says so: the reader can tell a platform that needs nothing from a
 * platform whose fix is missing.
 */
ATF_TC_WITHOUT_HEAD(boot_message_without_a_quirk);
ATF_TC_BODY(boot_message_without_a_quirk, tc)
{
	char buf[512];
	const char *msg;

	msg = platform_quirks_boot_message(PQ_REASON_MATCHED, "Ampere Altra",
	    PQ_QUIRK_NONE, "Ampere Altra erratum 82288 (PCIE_65)", NULL, 0,
	    buf, sizeof(buf));
	ATF_CHECK(msg != NULL);
	ATF_CHECK_STREQ(msg, "platform: Ampere Altra: no quirk in effect; "
	    "the fix for Ampere Altra erratum 82288 (PCIE_65) is not in this "
	    "kernel");
}

/*
 * A fix that asked before the platform was known keeps the safety quirks,
 * and the boot line and the reason say so, for a platform that matched,
 * for one that did not, and for a near miss.  Without the claim the
 * words are the plain ones.
 */
ATF_TC_WITHOUT_HEAD(early_answer_is_said);
ATF_TC_BODY(early_answer_is_said, tc)
{
	char buf[512];
	const char *msg;

	/* Not matched: the line is not NULL. */
	msg = platform_quirks_boot_message(PQ_REASON_NOT_MATCHED, NULL,
	    PQ_SAFETY_FLAGS, NULL, NULL, 1, buf, sizeof(buf));
	ATF_REQUIRE(msg != NULL);
	ATF_CHECK_STREQ(msg, "platform: a fix asked before the platform was "
	    "known: pcie_device_mappings align_fixup kept in effect (fail "
	    "safe)");

	/* Matched: the line of the platform, and the provisional answer. */
	msg = platform_quirks_boot_message(PQ_REASON_MATCHED, "Ampere Altra",
	    PQ_PCIE_ECAM_32BIT_READS | PQ_SAFETY_FLAGS, "the reference", NULL,
	    1, buf, sizeof(buf));
	ATF_REQUIRE(msg != NULL);
	ATF_CHECK(strstr(msg, "platform: Ampere Altra: ") == msg);
	ATF_CHECK(strstr(msg, "; a fix asked before the platform was "
	    "known: pcie_device_mappings align_fixup kept in effect (fail "
	    "safe)") != NULL);

	/* A near miss says both. */
	msg = platform_quirks_boot_message(PQ_REASON_NOT_MATCHED, NULL,
	    PQ_SAFETY_FLAGS, NULL, "Ampere Altra", 1, buf, sizeof(buf));
	ATF_REQUIRE(msg != NULL);
	ATF_CHECK(strstr(msg, "firmware of Ampere Altra not in the "
	    "registry") != NULL);
	ATF_CHECK(strstr(msg, "a fix asked before the platform was known") !=
	    NULL);

	/* The reasons that already fail safe say nothing more. */
	msg = platform_quirks_boot_message(PQ_REASON_UNREADABLE, NULL,
	    PQ_SAFETY_FLAGS, NULL, NULL, 1, buf, sizeof(buf));
	ATF_REQUIRE(msg != NULL);
	ATF_CHECK(strstr(msg, "a fix asked") == NULL);
	/* Without the claim, nothing changes. */
	msg = platform_quirks_boot_message(PQ_REASON_NOT_MATCHED, NULL,
	    PQ_QUIRK_NONE, NULL, NULL, 0, buf, sizeof(buf));
	ATF_CHECK_EQ(msg, NULL);

	/* The reason words. */
	ATF_CHECK_STREQ(platform_reason_word_for(PQ_REASON_MATCHED, 1),
	    "matched (provisional answer kept)");
	ATF_CHECK_STREQ(platform_reason_word_for(PQ_REASON_NOT_MATCHED, 1),
	    "not matched (provisional answer kept)");
	ATF_CHECK_STREQ(platform_reason_word_for(PQ_REASON_MATCHED, 0),
	    "matched");
	ATF_CHECK_STREQ(platform_reason_word_for(PQ_REASON_UNREADABLE, 1),
	    platform_reason_word(PQ_REASON_UNREADABLE));
}

/*
 * Every reason has a word of its own, and a value that is not a reason
 * is not "not matched": a corrupted reason is never hidden.
 */
ATF_TC_WITHOUT_HEAD(every_reason_has_a_word);
ATF_TC_BODY(every_reason_has_a_word, tc)
{
	static const int reasons[] = {
		PQ_REASON_MATCHED, PQ_REASON_NOT_MATCHED,
		PQ_REASON_UNREADABLE, PQ_REASON_NO_ACPI, PQ_REASON_UNDECIDED,
		PQ_REASON_ABSENT
	};
	size_t i, j;

	for (i = 0; i < nitems(reasons); i++) {
		ATF_CHECK(strcmp(platform_reason_word(reasons[i]),
		    "unknown reason") != 0);
		for (j = i + 1; j < nitems(reasons); j++)
			ATF_CHECK(strcmp(platform_reason_word(reasons[i]),
			    platform_reason_word(reasons[j])) != 0);
	}
	ATF_CHECK_STREQ(platform_reason_word(99), "unknown reason");
	ATF_CHECK_STREQ(platform_reason_word(-1), "unknown reason");
	ATF_CHECK_STREQ(platform_reason_word(PQ_REASON_ABSENT + 1),
	    "unknown reason");
}

/*
 * Before the decision the reason is a word, not nothing: a reader never
 * sees an empty reason next to quirks in effect.
 */
ATF_TC_WITHOUT_HEAD(reason_before_the_decision);
ATF_TC_BODY(reason_before_the_decision, tc)
{

	ATF_CHECK_STREQ(platform_reason_word(PQ_REASON_UNDECIDED),
	    "not yet decided");
	ATF_CHECK(strlen(platform_reason_word(PQ_REASON_UNDECIDED)) > 0);
}

/* CPD-OFF -- the ATF test list is the same boilerplate in every test file */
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
	ATF_TP_ADD_TC(tp, boot_message);
	ATF_TP_ADD_TC(tp, early_answer_is_said);
	ATF_TP_ADD_TC(tp, every_reason_has_a_word);
	ATF_TP_ADD_TC(tp, boot_message_of_the_registry);
	ATF_TP_ADD_TC(tp, boot_message_of_a_near_miss);
	ATF_TP_ADD_TC(tp, boot_message_without_a_quirk);
	ATF_TP_ADD_TC(tp, reason_before_the_decision);
	return (atf_no_error());
}
/* CPD-ON */
