/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The model of the decision that the tests of the decision share: the
 * decision object of the kernel, with the operations that touch the system
 * replaced by values and counters.  The counters are atomic, so that the
 * tests that run many threads on one model use the same one.
 */

#ifndef	_DECISION_MODEL_H_
#define	_DECISION_MODEL_H_

#include <stdatomic.h>
#include <string.h>
#include <unistd.h>

#include <sys/platform_quirks.h>

#include "fixtures.h"

struct model {
	struct platform_quirks		pq;
	struct platform_quirks_ops	ops;
	int		bus_is_acpi;
	int		lookup;		/* what the lookup finds */
	int		matched;	/* whether the identity matches */
	int		near_miss;	/* the identity is a near miss */
	atomic_int	publications;	/* decisions published */
	atomic_int	lookups;	/* lookups that were made */
	atomic_int	announced;	/* boot lines printed */
	atomic_uint	jitter;		/* time spent inside the lookup, in us */
};

static __inline int
op_bus_is_acpi(void *arg)
{

	return (((struct model *)arg)->bus_is_acpi);
}

/*
 * The identity of the platform.  On an ACPI boot it is the header of the
 * MCFG table; without ACPI it is the "compatible" property of the device
 * tree, which no identity of the registry matches.
 */
static __inline int
op_lookup(void *arg, struct platform_identity *id)
{
	struct model *m = arg;
	unsigned int j;

	atomic_fetch_add(&m->lookups, 1);
	j = atomic_load(&m->jitter);
	if (j != 0)
		usleep(j);
	fixture_machine_identity(id, m->bus_is_acpi, m->matched,
	    m->near_miss);
	return (m->lookup);
}

static __inline void
op_announce(void *arg, const char *msg)
{

	(void)msg;
	atomic_fetch_add(&((struct model *)arg)->announced, 1);
}

static __inline void
op_published(void *arg)
{
	struct model *m = arg;
	char buf[512];
	const char *msg;

	atomic_fetch_add(&m->publications, 1);
	/* As the kernel does: a line only when there is something to say. */
	msg = platform_quirks_boot_message(m->pq.reason, m->pq.name,
	    m->pq.flags, m->pq.reference, m->pq.near_name, m->pq.early, buf,
	    sizeof(buf));
	if (msg != NULL)
		m->ops.announce(m->ops.arg, msg);
}

static __inline void
model_init(struct model *m, int bus_is_acpi, int lookup, int matched,
    int near_miss)
{

	memset(m, 0, sizeof(*m));
	m->bus_is_acpi = bus_is_acpi;
	m->lookup = lookup;
	m->matched = matched;
	m->near_miss = near_miss;
	m->ops.bus_is_acpi = op_bus_is_acpi;
	m->ops.lookup = op_lookup;
	m->ops.announce = op_announce;
	m->ops.published = op_published;
	m->ops.arg = m;
	m->pq.ops = &m->ops;
}

#define	DECIDED(m)	platform_quirks_is_decided(&(m)->pq)

/* The flags, deciding first if nobody has. */
static __inline unsigned int
model_get_flags(struct model *m)
{

	return (platform_quirks_get_flags(&m->pq));
}

/* The flags, without deciding. */
static __inline unsigned int
model_peek_flags(struct model *m)
{

	return (platform_quirks_peek_flags(&m->pq));
}

/* The report of the arm64 nexus. */
static __inline void
model_acpi_tables(struct model *m, int usable)
{

	platform_quirks_report(&m->pq, usable);
}

#endif	/* _DECISION_MODEL_H_ */
