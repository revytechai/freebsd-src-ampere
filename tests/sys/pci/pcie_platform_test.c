/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The registration of platforms that declare properties of host bridges: made
 * up platforms register through the real mechanism, and each bridge, of any
 * segment and bus range, is resolved alone.
 */

#include <sys/param.h>

#include <stdint.h>
#include <string.h>

#include <atf-c.h>

#include <dev/pci/pcie_platform.h>

/* The table identities of the made-up machines, at their full width. */
#define	ALPHA_OEM_ID		"TESTCO"
#define	ALPHA_TABLE_ID		"ALPHA   "
#define	BETA_TABLE_ID		"BETA    "
#define	OTHER_OEM_ID		"OTHERS"
#define	OTHER_TABLE_ID		"OTHER   "

/* The segments that the platform "beta" claims, whatever the table says. */
#define	BETA_SEGMENT_FIRST	2
#define	BETA_SEGMENT_LAST	3

/* The bridges are asked in order and in reverse: the answer is the same. */
#define	ASK_ORDERS		2

static bool
same_table(const struct pcie_bridge_id *id, const char *oem,
    const char *table)
{

	return (memcmp(id->oem_id, oem, PCIE_OEM_ID_SIZE) == 0 &&
	    memcmp(id->oem_table_id, table, PCIE_OEM_TABLE_ID_SIZE) == 0);
}

/* "alpha" claims every host bridge of its table, wherever it is. */
static bool
alpha_claims(const struct pcie_bridge_id *id)
{

	return (same_table(id, ALPHA_OEM_ID, ALPHA_TABLE_ID));
}

/* "beta" claims the bridges of its table in two segments only. */
static bool
beta_claims(const struct pcie_bridge_id *id)
{

	return (same_table(id, ALPHA_OEM_ID, BETA_TABLE_ID) &&
	    id->segment >= BETA_SEGMENT_FIRST &&
	    id->segment <= BETA_SEGMENT_LAST);
}

static const struct pcie_platform alpha_platform = {
	.name = "alpha",
	.claims_bridge = alpha_claims,
	.props = { .ecam_read = PCIE_ECAM_MODE_ALIGNED_DWORD,
	    .windows = PCIE_WINDOWS_DEVICE },
};
PCIE_PLATFORM(alpha_platform);

/* The same table as "alpha", asking for nothing: the two disagree. */
static const struct pcie_platform gamma_platform = {
	.name = "gamma",
	.claims_bridge = alpha_claims,
	.props = { .ecam_read = PCIE_ECAM_MODE_AS_ASKED,
	    .windows = PCIE_WINDOWS_AS_ASKED },
};
PCIE_PLATFORM(gamma_platform);

static const struct pcie_platform beta_platform = {
	.name = "beta",
	.claims_bridge = beta_claims,
	.props = { .ecam_read = PCIE_ECAM_MODE_ALIGNED_DWORD,
	    .windows = PCIE_WINDOWS_AS_ASKED },
};
PCIE_PLATFORM(beta_platform);

/* A platform with no function claims nothing, and so reads as asked. */
static const struct pcie_platform nothing_platform = {
	.name = "nothing",
	.props = { .ecam_read = PCIE_ECAM_MODE_ALIGNED_DWORD },
};
PCIE_PLATFORM(nothing_platform);

static struct pcie_bridge_id
bridge(const char *oem, const char *table, u_int segment, u_int first,
    u_int last)
{
	struct pcie_bridge_id id = { .oem_id = oem, .oem_table_id = table,
	    .segment = segment, .bus_start = first, .bus_end = last };

	return (id);
}

/* A bridge that no platform claims is read as asked, as it always was. */
ATF_TC_WITHOUT_HEAD(unclaimed_bridge_reads_as_asked);
ATF_TC_BODY(unclaimed_bridge_reads_as_asked, tc)
{
	struct pcie_bridge_id id = bridge(OTHER_OEM_ID, OTHER_TABLE_ID,
	    0, 0, 0xff);
	struct pcie_bridge_resolved r = pcie_bridge_resolve(&id);

	ATF_CHECK_EQ(r.props.ecam_read, PCIE_ECAM_MODE_AS_ASKED);
	ATF_CHECK_EQ(r.props.windows, PCIE_WINDOWS_AS_ASKED);
	ATF_CHECK_EQ(r.nclaims, 0);
	ATF_CHECK(r.first_claim == NULL);
}

/*
 * Several bridges of one claimed table, in different segments and with
 * different bus ranges, all get the property; the same table with other
 * identifiers does not, in any order of asking.
 */
ATF_TC_WITHOUT_HEAD(every_bridge_of_a_claimed_table_gets_the_property);
ATF_TC_BODY(every_bridge_of_a_claimed_table_gets_the_property, tc)
{
	static const struct {
		u_int segment, first, last;
	} spans[] = {
		{ .segment = 0, .first = 0, .last = 0x7f },
		{ .segment = 1, .first = 0x80, .last = 0xff },
		{ .segment = 2, .first = 0, .last = 0x3f },
		{ .segment = 3, .first = 0, .last = 0xff },
		{ .segment = 0x7fff, .first = 0x10, .last = 0x20 }
	};
	struct pcie_bridge_id id;
	struct pcie_bridge_resolved r;
	u_int i, pass;

	for (pass = 0; pass < ASK_ORDERS; pass++)
		for (i = 0; i < nitems(spans); i++) {
			u_int s = pass == 0 ? i : nitems(spans) - 1 - i;

			id = bridge(ALPHA_OEM_ID, ALPHA_TABLE_ID,
			    spans[s].segment, spans[s].first, spans[s].last);
			r = pcie_bridge_resolve(&id);
			ATF_CHECK_EQ_MSG(r.props.ecam_read,
			    PCIE_ECAM_MODE_ALIGNED_DWORD, "segment %u",
			    spans[s].segment);
			ATF_CHECK_EQ_MSG(r.props.windows,
			    PCIE_WINDOWS_DEVICE, "segment %u",
			    spans[s].segment);
			id = bridge(OTHER_OEM_ID, OTHER_TABLE_ID,
			    spans[s].segment, spans[s].first, spans[s].last);
			r = pcie_bridge_resolve(&id);
			ATF_CHECK_EQ_MSG(r.props.ecam_read,
			    PCIE_ECAM_MODE_AS_ASKED, "segment %u",
			    spans[s].segment);
			ATF_CHECK_EQ(r.props.windows,
			    PCIE_WINDOWS_AS_ASKED);
			ATF_CHECK_EQ(r.nclaims, 0);
		}
}

/* A platform may claim by segment: one table, some bridges claimed. */
ATF_TC_WITHOUT_HEAD(a_platform_can_claim_by_segment);
ATF_TC_BODY(a_platform_can_claim_by_segment, tc)
{
	struct pcie_bridge_id id;
	struct pcie_bridge_resolved r;
	u_int seg;

	for (seg = 0; seg <= BETA_SEGMENT_LAST + 2; seg++) {
		id = bridge(ALPHA_OEM_ID, BETA_TABLE_ID, seg, 0, 0xff);
		r = pcie_bridge_resolve(&id);
		if (seg >= BETA_SEGMENT_FIRST && seg <= BETA_SEGMENT_LAST) {
			ATF_CHECK_EQ(r.props.ecam_read,
			    PCIE_ECAM_MODE_ALIGNED_DWORD);
			ATF_CHECK_STREQ(r.first_claim, "beta");
			/* It reads as it needs, and maps windows as asked. */
			ATF_CHECK_EQ(r.props.windows,
			    PCIE_WINDOWS_AS_ASKED);
			ATF_CHECK_EQ(r.nclaims, 1);
		} else {
			ATF_CHECK_EQ(r.props.ecam_read,
			    PCIE_ECAM_MODE_AS_ASKED);
			ATF_CHECK_EQ(r.nclaims, 0);
		}
	}
}

/*
 * Two platforms claim one bridge and disagree: the aligned dword read wins
 * whichever of them is registered first, and both are counted.
 */
ATF_TC_WITHOUT_HEAD(platforms_that_disagree_get_the_aligned_read);
ATF_TC_BODY(platforms_that_disagree_get_the_aligned_read, tc)
{
	struct pcie_bridge_id id = bridge(ALPHA_OEM_ID, ALPHA_TABLE_ID,
	    1, 0, 0xff);
	struct pcie_bridge_resolved r = pcie_bridge_resolve(&id);

	ATF_CHECK_EQ(r.nclaims, 2);
	ATF_CHECK_EQ(r.props.ecam_read, PCIE_ECAM_MODE_ALIGNED_DWORD);
	/* The Device windows of one win over those as asked of the other. */
	ATF_CHECK_EQ(r.props.windows, PCIE_WINDOWS_DEVICE);
	ATF_CHECK(strcmp(r.first_claim, "alpha") == 0 ||
	    strcmp(r.first_claim, "gamma") == 0);
}

/* A platform with no claim function claims nothing, whatever it declares. */
ATF_TC_WITHOUT_HEAD(a_platform_without_a_claim_function_claims_nothing);
ATF_TC_BODY(a_platform_without_a_claim_function_claims_nothing, tc)
{
	struct pcie_bridge_id id = bridge(OTHER_OEM_ID, OTHER_TABLE_ID,
	    0, 0, 0xff);
	struct pcie_bridge_resolved r = pcie_bridge_resolve(&id);

	ATF_CHECK(r.first_claim == NULL);
	ATF_CHECK_EQ(r.props.ecam_read, PCIE_ECAM_MODE_AS_ASKED);
}

/* A bridge is resolved from its own identity: nothing carries over. */
ATF_TC_WITHOUT_HEAD(bridges_share_no_state);
ATF_TC_BODY(bridges_share_no_state, tc)
{
	struct pcie_bridge_id a = bridge(ALPHA_OEM_ID, ALPHA_TABLE_ID,
	    0, 0, 0x7f);
	struct pcie_bridge_id o = bridge(OTHER_OEM_ID, OTHER_TABLE_ID,
	    1, 0x80, 0xff);
	struct pcie_bridge_resolved ra, ro, ra2;

	ra = pcie_bridge_resolve(&a);
	ro = pcie_bridge_resolve(&o);
	ra2 = pcie_bridge_resolve(&a);
	ATF_CHECK_EQ(ra.props.ecam_read, ra2.props.ecam_read);
	ATF_CHECK_EQ(ra.nclaims, ra2.nclaims);
	ATF_CHECK_EQ(ro.props.ecam_read, PCIE_ECAM_MODE_AS_ASKED);
}

/*
 * The registry is machine independent: this program is built from the header
 * under sys/dev/pci for whichever architecture runs it, and every platform
 * that registered itself is in the set exactly once, and nothing else is.
 */
ATF_TC_WITHOUT_HEAD(registry_builds_and_runs_on_this_architecture);
ATF_TC_BODY(registry_builds_and_runs_on_this_architecture, tc)
{
	const struct pcie_platform *expected[] = { &alpha_platform,
	    &gamma_platform, &beta_platform, &nothing_platform };
	const struct pcie_platform **p;
	u_int seen[nitems(expected)] = { 0 };
	u_int i, strangers = 0;

	SET_FOREACH(p, pcie_platforms) {
		for (i = 0; i < nitems(expected); i++)
			if (*p == expected[i])
				break;
		if (i == nitems(expected))
			strangers++;
		else
			seen[i]++;
	}
	ATF_CHECK_EQ(strangers, 0);
	for (i = 0; i < nitems(expected); i++)
		ATF_CHECK_EQ_MSG(seen[i], 1, "%s is in the set %u times",
		    expected[i]->name, seen[i]);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, unclaimed_bridge_reads_as_asked);
	ATF_TP_ADD_TC(tp, every_bridge_of_a_claimed_table_gets_the_property);
	ATF_TP_ADD_TC(tp, a_platform_can_claim_by_segment);
	ATF_TP_ADD_TC(tp, platforms_that_disagree_get_the_aligned_read);
	ATF_TP_ADD_TC(tp, a_platform_without_a_claim_function_claims_nothing);
	ATF_TP_ADD_TC(tp, bridges_share_no_state);
	ATF_TP_ADD_TC(tp, registry_builds_and_runs_on_this_architecture);
	return (atf_no_error());
}
