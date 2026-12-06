/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the line that the kernel prints at boot, and for the words of the
 * reasons: what is said for a platform that matched, for a near miss, for
 * a platform that could not be told apart, and when a fix asked before the
 * platform was known.
 */

#include <sys/param.h>

#include <string.h>

#include <sys/platform_quirks.h>

#include <atf-c.h>

#include "fixtures.h"

#include "decision_model.h"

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

	msg = platform_quirks_boot_message(PQ_REASON_MATCHED, FIXTURE_NAME,
	    PQ_PCIE_ECAM_32BIT_READS | PQ_PCIE_DEVICE_MAPPINGS |
	    PQ_ALIGN_FIXUP, FIXTURE_REFERENCE, NULL, 0, buf,
	    sizeof(buf));
	ATF_CHECK(msg != NULL);
	ATF_CHECK_STREQ(msg, "platform: Fixture Board: pcie_ecam_32bit_reads "
	    "pcie_device_mappings align_fixup (Fixture erratum 1)");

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
	msg = platform_quirks_boot_message(PQ_REASON_MATCHED, FIXTURE_NAME,
	    PQ_PCIE_ECAM_32BIT_READS | PQ_SAFETY_FLAGS, "the reference", NULL,
	    1, buf, sizeof(buf));
	ATF_REQUIRE(msg != NULL);
	ATF_CHECK(strstr(msg, "platform: Fixture Board: ") == msg);
	ATF_CHECK(strstr(msg, "; a fix asked before the platform was "
	    "known: pcie_device_mappings align_fixup kept in effect (fail "
	    "safe)") != NULL);

	/* A near miss says both. */
	msg = platform_quirks_boot_message(PQ_REASON_NOT_MATCHED, NULL,
	    PQ_SAFETY_FLAGS, NULL, FIXTURE_NAME, 1, buf, sizeof(buf));
	ATF_REQUIRE(msg != NULL);
	ATF_CHECK(strstr(msg, "firmware of Fixture Board not in the "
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
	memcpy(id.match.oem_id, FIXTURE_MCFG_OEM_ID, PLATFORM_OEM_ID_SIZE);
	memcpy(id.match.oem_table_id, FIXTURE_MCFG_OEM_TABLE_ID,
	    PLATFORM_OEM_TABLE_ID_SIZE);
	id.match.oem_revision = 1;
	platform_quirk_lookup(&id, &r);
	ATF_REQUIRE_EQ(r.matched, 1);
	msg = platform_quirks_boot_message(PQ_REASON_MATCHED, r.name, r.flags,
	    r.reference, r.near_name, 0, buf, sizeof(buf));
	ATF_CHECK(msg != NULL);
	/* No gap in the line. */
	ATF_CHECK(strstr(msg, ":  (") == NULL);
	ATF_CHECK(strstr(msg, "platform: Fixture Board: ") == msg);
	/* The reference is there, and the quirks are named. */
	ATF_CHECK(strstr(msg, FIXTURE_REFERENCE) !=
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
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0, 0);
	m.near_miss = 1;
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.pq.reason, PQ_REASON_NOT_MATCHED);
	ATF_CHECK_EQ(m.pq.flags, PQ_QUIRK_NONE);
	ATF_REQUIRE(m.pq.near_name != NULL);
	ATF_CHECK_STREQ(m.pq.near_name, FIXTURE_NAME);
	ATF_CHECK_EQ(m.announced, 1);

	/* The words of the line. */
	msg = platform_quirks_boot_message(PQ_REASON_NOT_MATCHED, NULL,
	    PQ_QUIRK_NONE, NULL, FIXTURE_NAME, 0, buf, sizeof(buf));
	ATF_REQUIRE(msg != NULL);
	ATF_CHECK_STREQ(msg, "platform: firmware of Fixture Board not in the "
	    "registry: no quirk in effect; check the firmware tables and "
	    "hw.platform.reason, and see platform_quirks(4)");

	/* A platform of another vendor says nothing. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0, 0);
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

	msg = platform_quirks_boot_message(PQ_REASON_MATCHED, FIXTURE_NAME,
	    PQ_QUIRK_NONE, FIXTURE_REFERENCE, NULL, 0,
	    buf, sizeof(buf));
	ATF_CHECK(msg != NULL);
	ATF_CHECK_STREQ(msg, "platform: Fixture Board: no quirk in effect; "
	    "the fix for Fixture erratum 1 is not in this "
	    "kernel");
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

/*
 * A platform with more than one reference and no quirk says that the fixes
 * are not in the kernel, not that one fix is, and gives the references last.
 */
ATF_TC_WITHOUT_HEAD(boot_message_without_quirks_for_two_references);
ATF_TC_BODY(boot_message_without_quirks_for_two_references, tc)
{
	char buf[512];
	const char *msg;

	msg = platform_quirks_boot_message(PQ_REASON_MATCHED, FIXTURE_NAME,
	    PQ_QUIRK_NONE, "Fixture erratum 1; Fixture erratum 2", NULL, 0,
	    buf, sizeof(buf));
	ATF_REQUIRE(msg != NULL);
	ATF_CHECK_STREQ(msg, "platform: Fixture Board: no quirk in effect; "
	    "these fixes are not in this kernel: Fixture erratum 1; Fixture "
	    "erratum 2");
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, boot_message);
	ATF_TP_ADD_TC(tp, early_answer_is_said);
	ATF_TP_ADD_TC(tp, every_reason_has_a_word);
	ATF_TP_ADD_TC(tp, boot_message_of_the_registry);
	ATF_TP_ADD_TC(tp, boot_message_of_a_near_miss);
	ATF_TP_ADD_TC(tp, boot_message_without_a_quirk);
	ATF_TP_ADD_TC(tp, boot_message_without_quirks_for_two_references);
	ATF_TP_ADD_TC(tp, reason_before_the_decision);
	return (atf_no_error());
}
