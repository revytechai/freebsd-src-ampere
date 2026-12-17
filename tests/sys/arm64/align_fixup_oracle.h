/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The one oracle that every test of the alignment fault fixup asks "is this
 * Device memory?": a model of the memory, selected through the argument of the
 * callback, with the answer, a range, a limit and a hole as knobs.
 */

#ifndef	_ALIGN_FIXUP_ORACLE_H_
#define	_ALIGN_FIXUP_ORACLE_H_

#include <stdint.h>

/* The size of the hole of a model: one page of Normal memory. */
#define	DEV_HOLE_BYTES		4096
/* The access type that a model accepts from the callback: any of them. */
#define	DEV_ANY_ACCESS		(-1)

struct dev_model {
	int		answer;		/* the answer if nothing else applies */
	uint64_t	limit;		/* nonzero: not Device from here up */
	uint64_t	hole;		/* nonzero: a Normal page here */
	uint64_t	lo;		/* with len: Device in [lo, lo + len) */
	uint64_t	len;		/* nonzero: the range applies */
	int		expect_write;	/* the access type to be asked about */
	int		wrong_write;	/* the times it was asked the other */
	int		calls;		/* the times the model was asked */
};

/* Every model starts as "Device everywhere, any access type". */
#define	DEV_MODEL_INIT	\
	{ .answer = 1, .expect_write = DEV_ANY_ACCESS }

/* The model that a callback with no argument asks. */
static struct dev_model dev_default = DEV_MODEL_INIT;

/* Is addr Device memory?  "arg" is the model, or NULL for the default one. */
static __inline int
isdev(uint64_t addr, int write, void *arg)
{
	struct dev_model *m = arg != NULL ? arg : &dev_default;

	m->calls++;
	if (m->expect_write != DEV_ANY_ACCESS && write != m->expect_write)
		m->wrong_write++;
	if (m->limit != 0 && addr >= m->limit)
		return (0);
	if (m->hole != 0 && addr - m->hole < DEV_HOLE_BYTES)
		return (0);
	if (m->len != 0)
		return (addr - m->lo < m->len);
	return (m->answer);
}

#endif	/* _ALIGN_FIXUP_ORACLE_H_ */
