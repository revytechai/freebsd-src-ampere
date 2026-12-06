/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the tests of the decision of the forced device mappings share: the
 * stand-ins for the memory attributes, the windows and the RAM, and the
 * model of the decision with the knobs of the domain.
 */

#ifndef	_PCIE_MAPPINGS_MODEL_H_
#define	_PCIE_MAPPINGS_MODEL_H_

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <linux/pcie_mappings.h>
#include <sys/platform_quirks.h>

#include <atf-c.h>

#include "fixtures.h"
#include "fixtures/fixture_memory.h"

/* Distinct stand-ins for VM_MEMATTR_UNCACHEABLE, _WRITE_COMBINING, _DEVICE. */
#define	UC	1
#define	WC	2
#define	DEV	3
#define	OTHER	4

#define	PCIE_PA		0x200000000000UL	/* the first device window */
#define	OTHER_PA	0x100000000000UL	/* outside every window */

/* The device windows of the row of the made-up platform of the registry. */
static const struct platform_window fixture_windows[] = {
	{ 0, FIXTURE_WINDOW_LOW_END },
	{ FIXTURE_WINDOW_HIGH0_START, FIXTURE_WINDOW_HIGH0_END },
	{ FIXTURE_WINDOW_HIGH1_START, FIXTURE_WINDOW_HIGH1_END },
};
#define	NFIXTURE_WINDOWS	nitems(fixture_windows)

static const struct lkpi_pcie_mappings_attrs at = {
	.uc = UC, .wc = WC, .dev = DEV,
	.windows = fixture_windows, .nwindows = NFIXTURE_WINDOWS
};
static const uint64_t ram[] = { 0x40000000UL, 0x80000000UL };
#define	NRAM		nitems(ram)

static __inline int
fixture_range(uint64_t pa, uint64_t size, const uint64_t *r, u_int nr)
{

	return (lkpi_pcie_mappings_range(pa, size, r, nr, fixture_windows,
	    NFIXTURE_WINDOWS));
}

/*
 * The identities the model looks up.  The fields are the ones of an ACPI
 * table header, compared over their full width: the OEM id is six bytes
 * and the table id eight, both space padded, so the copies are of exactly
 * that many bytes.
 */
static const char model_oem_fixture[] = FIXTURE_MCFG_OEM_ID;
static const char model_oem_other[] = "MRVL  ";
static const char model_table_fixture[] = FIXTURE_MCFG_OEM_TABLE_ID;
static const char model_table_other[] = "CN9130  ";

_Static_assert(sizeof(model_oem_fixture) - 1 == PLATFORM_OEM_ID_SIZE,
    "the OEM id is six bytes");
_Static_assert(sizeof(model_oem_other) - 1 == PLATFORM_OEM_ID_SIZE,
    "the OEM id is six bytes");
_Static_assert(sizeof(model_table_fixture) - 1 == PLATFORM_OEM_TABLE_ID_SIZE,
    "the table id is eight bytes");
_Static_assert(sizeof(model_table_other) - 1 == PLATFORM_OEM_TABLE_ID_SIZE,
    "the table id is eight bytes");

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

static __inline int
op_bus_is_acpi(void *arg)
{

	return (((struct model *)arg)->bus_is_acpi);
}

static __inline int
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
		memcpy(id->match.oem_id, model_oem_fixture,
		    PLATFORM_OEM_ID_SIZE);
		memcpy(id->match.oem_table_id, model_table_fixture,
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

static __inline void
op_announce(void *arg, const char *msg)
{

	(void)msg;
	((struct model *)arg)->announced++;
}

static __inline void
op_published(void *arg)
{

	((struct model *)arg)->publications++;
}

static __inline void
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
static __inline void
model_acpi_tables(struct model *m, int usable)
{

	platform_quirks_report(&m->pq, usable);
}


/*
 * The state of the knobs, as the kernel computes it: the same helpers,
 * so that the model and the kernel cannot disagree.  The mapping path
 * asks the registry for the state, deciding it if nobody has: that is
 * what the kernel does, so that the state does not change under a driver
 * that has already mapped.
 */
static __inline int
model_mappings_active(struct model *m)
{

	return (platform_pcie_mappings_active_of(&m->pq,
	    m->mappings_setting));
}

/* The same question without deciding: the fault path. */
static __inline int
model_mappings_peek(struct model *m)
{

	return (platform_pcie_mappings_peek_of(&m->pq,
	    m->mappings_setting));
}

static __inline int
model_mappings_decided(struct model *m)
{

	return (platform_pcie_mappings_active_in(m->mappings_setting,
	    platform_quirks_decided_flags(&m->pq)));
}

/* Has the decision been made? */
static __inline int
model_decided(struct model *m)
{

	return (platform_quirks_is_decided(&m->pq));
}

static __inline int
model_fixup_active(struct model *m)
{

	return (platform_align_fixup_active_in(m->fixup_setting,
	    platform_quirks_peek_flags(&m->pq), model_mappings_peek(m)));
}

static __inline int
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
static __inline int
model_ioremap_wc_attr(struct model *m)
{

	return (lkpi_pcie_mappings_ioremap_wc_attr(
	    lkpi_pcie_mappings_mode(model_mappings_active(m)), PCIE_PA, 0x1000,
	    &at, ram, NRAM));
}

#endif	/* _PCIE_MAPPINGS_MODEL_H_ */
