/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Tests for the forced device mappings of a platform: when the decision
 * about the quirks of the platform is made, what the mappings of a device
 * window get, and what the knob of the forced mappings does where the
 * platform needs them.
 *
 * The model below is built from the same helpers as the kernel
 * (sys/arm64/arm64/platform_quirks.c and <sys/platform_quirks.h>); only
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

#include <linux/pcie_mappings.h>
#include <sys/platform_quirks.h>

#include <atf-c.h>

/* Distinct stand-ins for VM_MEMATTR_UNCACHEABLE, _WRITE_COMBINING, _DEVICE. */
#define	UC	1
#define	WC	2
#define	DEV	3
#define	OTHER	4

#define	PCIE_PA		0x200000000000UL	/* the first device window */
#define	OTHER_PA	0x100000000000UL	/* outside every window */

/* The device windows of the Ampere Altra row of the registry. */
static const struct platform_window altra_windows[] = {
	{ 0, PQ_ALTRA_WINDOW_LOW_END },
	{ PQ_ALTRA_WINDOW_HIGH0_START, PQ_ALTRA_WINDOW_HIGH0_END },
	{ PQ_ALTRA_WINDOW_HIGH1_START, PQ_ALTRA_WINDOW_HIGH1_END },
};
#define	NALTRA_WINDOWS	nitems(altra_windows)

static const struct lkpi_pcie_mappings_attrs at = {
	.uc = UC, .wc = WC, .dev = DEV,
	.windows = altra_windows, .nwindows = NALTRA_WINDOWS
};
static const uint64_t ram[] = { 0x40000000UL, 0x80000000UL };
#define	NRAM		nitems(ram)

static int
altra_range(uint64_t pa, uint64_t size, const uint64_t *r, u_int nr)
{

	return (lkpi_pcie_mappings_range(pa, size, r, nr, altra_windows,
	    NALTRA_WINDOWS));
}

/*
 * The identities the model looks up.  The fields are the ones of an ACPI
 * table header, compared over their full width: the OEM id is six bytes
 * and the table id eight, both space padded, so the copies are of exactly
 * that many bytes.
 */
static const char model_oem_ampere[] = "Ampere";
static const char model_oem_other[] = "MRVL  ";
static const char model_table_altra[] = "Altra   ";
static const char model_table_other[] = "CN9130  ";

_Static_assert(sizeof(model_oem_ampere) - 1 == PLATFORM_OEM_ID_SIZE,
    "the OEM id is six bytes");
_Static_assert(sizeof(model_oem_other) - 1 == PLATFORM_OEM_ID_SIZE,
    "the OEM id is six bytes");
_Static_assert(sizeof(model_table_altra) - 1 == PLATFORM_OEM_TABLE_ID_SIZE,
    "the table id is eight bytes");
_Static_assert(sizeof(model_table_other) - 1 == PLATFORM_OEM_TABLE_ID_SIZE,
    "the table id is eight bytes");

/* CPD-OFF -- the model of the decision is the same in every test of it */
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
	int		publications;	/* decisions published */
	int		lookups;	/* lookups that were made */
	int		announced;	/* boot lines printed */
	useconds_t	delay;		/* time spent inside the decision */
	/* The knob of the forced mappings, as the operator set it. */
	int		mappings_setting;
	/* The knob of the alignment fault fixup, as the operator set it. */
	int		fixup_setting;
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

	m->lookups++;
	if (m->delay != 0)
		usleep(m->delay);
	memset(id, 0, sizeof(*id));
	id->match.kind = PMK_ACPI_OEM;
	memcpy(id->match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	if (m->matched) {
		memcpy(id->match.oem_id, model_oem_ampere,
		    PLATFORM_OEM_ID_SIZE);
		memcpy(id->match.oem_table_id, model_table_altra,
		    PLATFORM_OEM_TABLE_ID_SIZE);
		id->match.oem_revision = 1;
	} else {
		memcpy(id->match.oem_id, model_oem_other,
		    PLATFORM_OEM_ID_SIZE);
		memcpy(id->match.oem_table_id, model_table_other,
		    PLATFORM_OEM_TABLE_ID_SIZE);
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

	((struct model *)arg)->publications++;
}

static void
model_init(struct model *m, int bus_is_acpi, int lookup, int matched)
{

	memset(m, 0, sizeof(*m));
	m->bus_is_acpi = bus_is_acpi;
	m->lookup = lookup;
	m->matched = matched;
	m->mappings_setting = PQ_VALUE_AUTO;
	m->fixup_setting = PQ_VALUE_AUTO;
	m->ops.bus_is_acpi = op_bus_is_acpi;
	m->ops.lookup = op_lookup;
	m->ops.announce = op_announce;
	m->ops.published = op_published;
	m->ops.arg = m;
	m->pq.ops = &m->ops;
}

#define	DECIDED(m)	platform_quirks_is_decided(&(m)->pq)

/* The report of the arm64 nexus. */
static void
model_acpi_tables(struct model *m, int usable)
{

	platform_quirks_report(&m->pq, usable);
}

/* CPD-ON */

/*
 * The state of the knobs, as the kernel computes it: the same helpers,
 * so that the model and the kernel cannot disagree.  The mapping path
 * asks the registry for the state, deciding it if nobody has: that is
 * what the kernel does, so that the state does not change under a driver
 * that has already mapped.
 */
static int
model_mappings_active(struct model *m)
{

	return (platform_pcie_mappings_active_of(&m->pq,
	    m->mappings_setting));
}

/* The same question without deciding: the fault path. */
static int
model_mappings_peek(struct model *m)
{

	return (platform_pcie_mappings_peek_of(&m->pq,
	    m->mappings_setting));
}

static int
model_mappings_decided(struct model *m)
{

	return (platform_pcie_mappings_active_in(m->mappings_setting,
	    platform_quirks_decided_flags(&m->pq)));
}

/* Has the decision been made? */
static int
model_decided(struct model *m)
{

	return (platform_quirks_is_decided(&m->pq));
}

static int
model_fixup_active(struct model *m)
{

	return (platform_align_fixup_active_in(m->fixup_setting,
	    platform_quirks_peek_flags(&m->pq), model_mappings_peek(m)));
}

static int
model_fixup_required(struct model *m)
{

	return (platform_align_fixup_required_in(
	    platform_quirks_decided_flags(&m->pq), model_mappings_decided(m)));
}

/*
 * The attribute a kernel mapping of the first device window gets: Device
 * where the forced mappings are in effect, write-combining where they are
 * not.
 */
static int
model_ioremap_wc_attr(struct model *m)
{

	return (lkpi_pcie_mappings_ioremap_wc_attr(
	    lkpi_pcie_mappings_mode(model_mappings_active(m)), PCIE_PA, 0x1000,
	    &at, ram, NRAM));
}

/*
 * The case that was wrong: a driver that maps a BAR from the loader,
 * before anything else asked.  The mapping decides, and gets the forced
 * mappings.
 */
ATF_TC_WITHOUT_HEAD(the_first_mapping_gets_the_forced_mappings);
ATF_TC_BODY(the_first_mapping_gets_the_forced_mappings, tc)
{
	struct model m;

	/* A device tree boot with "on": the first mapping is covered. */
	model_init(&m, 0, PQ_LOOKUP_ABSENT, 0);
	m.mappings_setting = PQ_VALUE_ON;
	ATF_CHECK_EQ(model_ioremap_wc_attr(&m), DEV);

	/* A device tree boot without it: the mapping is stock. */
	model_init(&m, 0, PQ_LOOKUP_ABSENT, 0);
	ATF_CHECK_EQ(model_ioremap_wc_attr(&m), WC);

	/* An ACPI boot, the platform matched: decided by the report. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.publications, 1);
	ATF_CHECK((m.pq.flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK_EQ(model_ioremap_wc_attr(&m), DEV);

	/* Another platform: the mappings are stock. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(model_ioremap_wc_attr(&m), WC);
}

/*
 * The knob of the forced mappings: the platform wins.  Where the quirk is
 * in effect, "off" is refused, and the mappings are forced anyway.
 */
ATF_TC_WITHOUT_HEAD(off_is_refused_where_the_platform_needs_it);
ATF_TC_BODY(off_is_refused_where_the_platform_needs_it, tc)
{
	struct model m;

	/* The platform needs the forced mappings. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	model_acpi_tables(&m, 1);
	ATF_CHECK((m.pq.flags & PQ_PCIE_DEVICE_MAPPINGS) != 0);
	ATF_CHECK_EQ(model_mappings_active(&m), 1);
	ATF_CHECK_EQ(platform_knob_off_refused(PQ_VALUE_OFF, m.pq.flags,
	    PQ_PCIE_DEVICE_MAPPINGS), 1);

	/* Another platform: "off" is honoured. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(model_mappings_active(&m), 0);
	ATF_CHECK_EQ(platform_knob_off_refused(PQ_VALUE_OFF, m.pq.flags,
	    PQ_PCIE_DEVICE_MAPPINGS), 0);
}

/*
 * The alignment fault fixup follows the forced device mappings: a Device
 * mapping faults without it, so it cannot be turned off while they are in
 * effect.
 */
ATF_TC_WITHOUT_HEAD(the_fixup_follows_the_forced_mappings);
ATF_TC_BODY(the_fixup_follows_the_forced_mappings, tc)
{
	struct model m;

	/* The quirk of the fixup: on. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	model_acpi_tables(&m, 1);
	ATF_CHECK((m.pq.flags & PQ_ALIGN_FIXUP) != 0);
	ATF_CHECK_EQ(model_fixup_active(&m), 1);
	ATF_CHECK_EQ(model_fixup_required(&m), 1);

	/* Another platform: the fixup follows the setting. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(model_fixup_active(&m), 0);
	ATF_CHECK_EQ(model_fixup_required(&m), 0);
	m.fixup_setting = PQ_VALUE_ON;
	ATF_CHECK_EQ(model_fixup_active(&m), 1);
	/* Asked for, not needed: it can be turned off again. */
	m.fixup_setting = PQ_VALUE_OFF;
	ATF_CHECK_EQ(model_fixup_active(&m), 0);
	ATF_CHECK_EQ(model_fixup_required(&m), 0);
}

/*
 * The forced mappings of the operator, without the quirk of the platform:
 * the fixup is needed anyway, because a Device mapping faults without it.
 */
ATF_TC_WITHOUT_HEAD(the_fixup_is_required_by_the_forced_mappings);
ATF_TC_BODY(the_fixup_is_required_by_the_forced_mappings, tc)
{
	struct model m;

	/* No quirk at all: the operator asks for the mappings. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	model_acpi_tables(&m, 1);
	m.mappings_setting = PQ_VALUE_ON;
	ATF_CHECK_EQ(model_mappings_active(&m), 1);
	/* The fixup follows them, whatever its own setting says. */
	ATF_CHECK_EQ(model_fixup_active(&m), 1);
	ATF_CHECK_EQ(model_fixup_required(&m), 1);
	/* And it cannot be turned off. */
	m.fixup_setting = PQ_VALUE_OFF;
	ATF_CHECK_EQ(model_fixup_active(&m), 1);
	ATF_CHECK_EQ(model_fixup_required(&m), 1);
}

/*
 * The state does not change under a driver that has already mapped.  The
 * mapping path asks the registry for the state, and takes the provisional
 * answer when the platform is not known yet; the answer is remembered, so
 * that the report of the nexus does not change the mappings of the
 * drivers that are already running.
 */
ATF_TC_WITHOUT_HEAD(the_state_does_not_change_under_a_driver);
ATF_TC_BODY(the_state_does_not_change_under_a_driver, tc)
{
	struct model m;
	int before;

	/* An ACPI boot that has not reported yet: another machine. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	ATF_CHECK(!DECIDED(&m));
	/* The first mapping asks: the state is the provisional one. */
	before = model_mappings_active(&m);
	ATF_CHECK_EQ(before, 1);
	/* The report says that no row matched: the state is the same. */
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(m.publications, 1);
	ATF_CHECK_EQ(model_mappings_active(&m), before);
	ATF_CHECK_EQ(model_ioremap_wc_attr(&m), DEV);
}

/*
 * Before the decision nothing is required: a loader tunable of "off" is
 * accepted, and the platform has its say afterwards.
 */
ATF_TC_WITHOUT_HEAD(nothing_is_required_before_the_decision);
ATF_TC_BODY(nothing_is_required_before_the_decision, tc)
{
	struct model m;

	/* An ACPI boot that has not reported yet. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	ATF_CHECK(!DECIDED(&m));
	ATF_CHECK_EQ(model_fixup_required(&m), 0);
	ATF_CHECK_EQ(model_mappings_decided(&m), 0);
	ATF_CHECK_EQ(model_decided(&m), 0);

	/* The report decides: now the platform needs the fixup. */
	model_acpi_tables(&m, 1);
	ATF_CHECK(DECIDED(&m));
	ATF_CHECK_EQ(model_decided(&m), 1);
	ATF_CHECK_EQ(model_fixup_required(&m), 1);
}

/* CPD-OFF -- the ATF test list is the same boilerplate in every test file */
/*
 * The device windows are a property of the row of the platform: the
 * decision carries those of the row that matched, a peek says nothing
 * before the decision (every range that is not RAM), and a platform that
 * was not told apart has none.
 */
ATF_TC_WITHOUT_HEAD(the_windows_come_from_the_row);
ATF_TC_BODY(the_windows_come_from_the_row, tc)
{
	const struct platform_window *w;
	struct model m;
	size_t n;

	/* The row of the registry carries them. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	w = platform_quirks_peek_windows(&m.pq, &n);
	ATF_CHECK_EQ(w, NULL);
	ATF_CHECK_EQ(n, 0);
	model_acpi_tables(&m, 1);
	ATF_REQUIRE(DECIDED(&m));
	w = platform_quirks_peek_windows(&m.pq, &n);
	ATF_REQUIRE(w != NULL);
	ATF_REQUIRE_EQ(n, NALTRA_WINDOWS);
	ATF_CHECK_EQ(w[0].start, 0);
	ATF_CHECK_EQ(w[0].end, PQ_ALTRA_WINDOW_LOW_END);
	ATF_CHECK_EQ(w[1].start, PQ_ALTRA_WINDOW_HIGH0_START);
	ATF_CHECK_EQ(w[1].end, PQ_ALTRA_WINDOW_HIGH0_END);
	ATF_CHECK_EQ(w[2].start, PQ_ALTRA_WINDOW_HIGH1_START);
	ATF_CHECK_EQ(w[2].end, PQ_ALTRA_WINDOW_HIGH1_END);
	/* The windows are the ones the tests of the policy use. */
	ATF_CHECK(altra_range(PCIE_PA, 0x1000, ram, NRAM));
	ATF_CHECK(lkpi_pcie_mappings_range(PCIE_PA, 0x1000, ram, NRAM, w, n));

	/* A platform that matched no row has none: every range but RAM. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 0);
	model_acpi_tables(&m, 1);
	ATF_REQUIRE(DECIDED(&m));
	w = platform_quirks_peek_windows(&m.pq, &n);
	ATF_CHECK_EQ(w, NULL);
	ATF_CHECK_EQ(n, 0);

	/* So has one that could not be told apart (fail safe). */
	model_init(&m, 1, PQ_LOOKUP_FAILED, 0);
	model_acpi_tables(&m, 1);
	ATF_REQUIRE(DECIDED(&m));
	ATF_CHECK_EQ(platform_quirks_peek_windows(&m.pq, &n), NULL);
	ATF_CHECK_EQ(n, 0);
	model_init(&m, 1, PQ_LOOKUP_ABSENT, 0);
	model_acpi_tables(&m, 1);
	ATF_CHECK_EQ(platform_quirks_peek_windows(&m.pq, &n), NULL);

	/* A boot without ACPI matches no row of ours: none. */
	model_init(&m, 0, PQ_LOOKUP_FOUND, 0);
	platform_quirks_ensure(&m.pq);
	ATF_CHECK_EQ(platform_quirks_peek_windows(&m.pq, &n), NULL);
	ATF_CHECK_EQ(n, 0);

	/* An early claim keeps the safety quirks, and the row's windows. */
	model_init(&m, 1, PQ_LOOKUP_FOUND, 1);
	ATF_CHECK_EQ(platform_quirks_take_provisional(&m.pq), 1);
	ATF_CHECK_EQ(platform_quirks_peek_windows(&m.pq, &n), NULL);
	model_acpi_tables(&m, 1);
	w = platform_quirks_peek_windows(&m.pq, &n);
	ATF_REQUIRE(w != NULL);
	ATF_CHECK_EQ(n, NALTRA_WINDOWS);
}

/*
 * The registry carries the windows of the row: a row with windows gives
 * them, the first row that has any wins, a row without any gives none, and
 * a row whose count is zero gives none.
 */
ATF_TC_WITHOUT_HEAD(the_lookup_carries_the_windows);
ATF_TC_BODY(the_lookup_carries_the_windows, tc)
{
	static const struct platform_window first[] = { { 0x1000, 0x2000 } };
	static const struct platform_window second[] = {
		{ 0x4000, 0x5000 }, { 0x6000, 0x7000 }
	};
	struct platform_quirk_entry table[3];
	struct platform_quirk_result r;
	struct platform_identity id;

	memset(&id, 0, sizeof(id));
	id.match.kind = PMK_ACPI_OEM;
	memcpy(id.match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	memcpy(id.match.oem_id, model_oem_other, PLATFORM_OEM_ID_SIZE);
	memcpy(id.match.oem_table_id, model_table_other,
	    PLATFORM_OEM_TABLE_ID_SIZE);
	memset(table, 0, sizeof(table));
	table[0].match = (struct platform_match){ .kind = PMK_ACPI_OEM };
	memcpy(table[0].match.signature, "MCFG", PLATFORM_SIGNATURE_SIZE);
	memcpy(table[0].match.oem_id, model_oem_other, PLATFORM_OEM_ID_SIZE);
	memcpy(table[0].match.oem_table_id, model_table_other,
	    PLATFORM_OEM_TABLE_ID_SIZE);
	table[0].name = "first";
	table[1] = table[0];
	table[2] = table[0];

	/* No windows in any row: none. */
	platform_quirk_lookup_in(table, 3, &id, &r);
	ATF_CHECK_EQ(r.matched, 1);
	ATF_CHECK_EQ(r.windows, NULL);
	ATF_CHECK_EQ(r.nwindows, 0);

	/* A row with a count of zero has none. */
	table[0].windows = first;
	table[0].nwindows = 0;
	platform_quirk_lookup_in(table, 3, &id, &r);
	ATF_CHECK_EQ(r.windows, NULL);

	/* The first row that has windows wins. */
	table[1].windows = second;
	table[1].nwindows = nitems(second);
	table[2].windows = first;
	table[2].nwindows = nitems(first);
	platform_quirk_lookup_in(table, 3, &id, &r);
	ATF_CHECK_EQ(r.windows, second);
	ATF_CHECK_EQ(r.nwindows, 2);

	/* Another platform's windows, with the same fix: no change to it. */
	ATF_CHECK(lkpi_pcie_mappings_range(0x4000, 0x1000, NULL, 0, r.windows,
	    r.nwindows));
	ATF_CHECK(lkpi_pcie_mappings_range(0x6fff, 0x10, NULL, 0, r.windows,
	    r.nwindows));
	ATF_CHECK(!lkpi_pcie_mappings_range(0x5000, 0x1000, NULL, 0,
	    r.windows, r.nwindows));
	ATF_CHECK(!lkpi_pcie_mappings_range(0x7000, 0x1000, NULL, 0,
	    r.windows, r.nwindows));
	ATF_CHECK(!lkpi_pcie_mappings_range(0x3fff, 1, NULL, 0, r.windows,
	    r.nwindows));
	ATF_CHECK(lkpi_pcie_mappings_range(0x3fff, 2, NULL, 0, r.windows,
	    r.nwindows));
	/* None of the Altra windows are in it. */
	ATF_CHECK(!lkpi_pcie_mappings_range(PCIE_PA, 0x1000, NULL, 0,
	    r.windows, r.nwindows));

	/* A platform that does not match has no windows. */
	memset(id.match.oem_id, 'X', PLATFORM_OEM_ID_SIZE);
	platform_quirk_lookup_in(table, 3, &id, &r);
	ATF_CHECK_EQ(r.matched, 0);
	ATF_CHECK_EQ(r.windows, NULL);
	ATF_CHECK_EQ(r.nwindows, 0);
}

/*
 * A platform whose windows are not known takes every range that is not
 * RAM for a window; a platform with an empty list of windows has none.
 */
ATF_TC_WITHOUT_HEAD(unknown_windows_are_every_range_but_ram);
ATF_TC_BODY(unknown_windows_are_every_range_but_ram, tc)
{
	static const struct platform_window one[] = { { 0x1000, 0x2000 } };

	ATF_CHECK(lkpi_pcie_mappings_range(OTHER_PA, 0x1000, ram, NRAM, NULL,
	    0));
	ATF_CHECK(lkpi_pcie_mappings_range(0, 0x1000, ram, NRAM, NULL, 0));
	/* RAM is never a window. */
	ATF_CHECK(!lkpi_pcie_mappings_range(0x50000000UL, 0x1000, ram, NRAM,
	    NULL, 0));
	/* The last byte before RAM and the first one after it. */
	ATF_CHECK(lkpi_pcie_mappings_range(0x3fffffffUL, 1, ram, NRAM, NULL,
	    0));
	ATF_CHECK(!lkpi_pcie_mappings_range(0x3fffffffUL, 2, ram, NRAM, NULL,
	    0));
	ATF_CHECK(lkpi_pcie_mappings_range(0x80000000UL, 1, ram, NRAM, NULL,
	    0));
	/* An empty range is in none. */
	ATF_CHECK(!lkpi_pcie_mappings_range(OTHER_PA, 0, ram, NRAM, NULL, 0));
	/* A list with no window is none, whatever the count says. */
	ATF_CHECK(!lkpi_pcie_mappings_range(OTHER_PA, 0x1000, ram, NRAM, one,
	    0));
	/* The exact edges of a window: [start, end). */
	ATF_CHECK(lkpi_pcie_mappings_range(0x1000, 1, NULL, 0, one, 1));
	ATF_CHECK(lkpi_pcie_mappings_range(0x1fff, 1, NULL, 0, one, 1));
	ATF_CHECK(!lkpi_pcie_mappings_range(0x2000, 1, NULL, 0, one, 1));
	ATF_CHECK(!lkpi_pcie_mappings_range(0xfff, 1, NULL, 0, one, 1));
	ATF_CHECK(lkpi_pcie_mappings_range(0xfff, 2, NULL, 0, one, 1));
	/* An empty window overlaps nothing. */
	{
		static const struct platform_window empty[] = {
			{ 0x1000, 0x1000 }
		};

		ATF_CHECK(!lkpi_pcie_mappings_range(0, 0x4000, NULL, 0, empty,
		    1));
	}
	/* The attribute follows the windows of the platform. */
	{
		struct lkpi_pcie_mappings_attrs other = at;

		other.windows = one;
		other.nwindows = 1;
		ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(LKMAP_MODE_KERNEL,
		    LKMAP_SCOPE_KERNEL, 0x1000, 0x1000, WC, &other, NULL, 0),
		    DEV);
		ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(LKMAP_MODE_KERNEL,
		    LKMAP_SCOPE_KERNEL, PCIE_PA, 0x1000, WC, &other, NULL, 0),
		    WC);
		/* Unknown windows: the Device attribute everywhere else. */
		other.windows = NULL;
		other.nwindows = 0;
		ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(LKMAP_MODE_KERNEL,
		    LKMAP_SCOPE_KERNEL, PCIE_PA, 0x1000, WC, &other, ram,
		    NRAM), DEV);
		ATF_CHECK_EQ(lkpi_pcie_mappings_memattr(LKMAP_MODE_KERNEL,
		    LKMAP_SCOPE_KERNEL, 0x50000000UL, 0x1000, WC, &other, ram,
		    NRAM), WC);
	}
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, the_first_mapping_gets_the_forced_mappings);
	ATF_TP_ADD_TC(tp, the_windows_come_from_the_row);
	ATF_TP_ADD_TC(tp, the_lookup_carries_the_windows);
	ATF_TP_ADD_TC(tp, unknown_windows_are_every_range_but_ram);
	ATF_TP_ADD_TC(tp, off_is_refused_where_the_platform_needs_it);
	ATF_TP_ADD_TC(tp, the_fixup_follows_the_forced_mappings);
	ATF_TP_ADD_TC(tp, the_fixup_is_required_by_the_forced_mappings);
	ATF_TP_ADD_TC(tp, the_state_does_not_change_under_a_driver);
	ATF_TP_ADD_TC(tp, nothing_is_required_before_the_decision);
	return (atf_no_error());
}
/* CPD-ON */
