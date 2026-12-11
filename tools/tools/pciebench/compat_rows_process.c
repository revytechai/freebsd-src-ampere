/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The row of fork(): a child that inherits a mapping of a window must see the
 * same attribute through it that its parent does, because the permission and the
 * attribute of a mapping travel together.  The child's accesses are made in the
 * child, and each outcome comes back as the exit status.
 */

#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/param.h>

#include <errno.h>
#include <stdlib.h>
#include <unistd.h>

#include "compat_internal.h"

/* The exit status of a child that could not report: not an outcome. */
#define	CHILD_FAILED	(COMPAT_OUTCOME_COUNT + 1)
_Static_assert(CHILD_FAILED >= COMPAT_OUTCOME_COUNT,
    "CHILD_FAILED must be outside the outcome range");

enum child_job {
	CHILD_RO_UNALIGNED,
	CHILD_RW_UNALIGNED,
	CHILD_RW_STORE,
	CHILD_JOBS,
};

static const char *const child_id[CHILD_JOBS] = {
	[CHILD_RO_UNALIGNED] = "fork.child.ro_unaligned",
	[CHILD_RW_UNALIGNED] = "fork.child.rw_unaligned",
	[CHILD_RW_STORE] = "fork.child.rw_store",
};

/* The access of one job; the exit status is its outcome. */
static int
child_run(const struct compat_ctx *c, enum child_job job,
    const struct compat_view *ro, const struct compat_view *rw)
{
	switch (job) {
	case CHILD_RO_UNALIGNED:
		return ((int)compat_do(c, ro, ACCESS_LOAD_UNALIGNED_8).outcome);
	case CHILD_RW_UNALIGNED:
		return ((int)compat_do(c, rw, ACCESS_LOAD_UNALIGNED_8).outcome);
	default:
		if (!compat_may_store(c, rw))
			return ((int)COMPAT_NOT_RUN);
		return ((int)compat_do(c, rw, ACCESS_STORE_ALIGNED).outcome);
	}
}

/* The outcome the child of a job reported, or CHILD_FAILED. */
static int
child_outcome(const struct compat_ctx *c, enum child_job job,
    const struct compat_view *ro, const struct compat_view *rw)
{
	int status;
	pid_t pid = fork();

	if (pid < 0)
		return (CHILD_FAILED);
	if (pid == 0)
		_exit(child_run(c, job, ro, rw));
	if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status))
		return (CHILD_FAILED);
	return (WEXITSTATUS(status));
}

void
compat_rows_process(struct compat_ctx *c)
{
	struct compat_view ro, rw;
	bool store;

	compat_map(c, MAP_ACCESS_READ_ONLY, VM_MEMATTR_WRITE_COMBINING, 0,
	    NULL, &ro);
	compat_map(c, MAP_ACCESS_READ_WRITE, VM_MEMATTR_WRITE_COMBINING, 0,
	    NULL, &rw);
	if (ro.base != NULL && rw.base != NULL) {
		store = compat_may_store(c, &rw);
		/* Touch both, so that the pages the child inherits are mapped. */
		(void)compat_do(c, &ro, ACCESS_LOAD_ALIGNED);
		(void)compat_do(c, &rw, ACCESS_LOAD_ALIGNED);
		for (int job = 0; job < CHILD_JOBS; job++) {
			enum compat_class cls = job == CHILD_RO_UNALIGNED ?
			    COMPAT_CLASS_SAME : COMPAT_CLASS_UNTIL_EL0_FIXUP;
			int out;

			if (job == CHILD_RW_STORE && !store) {
				compat_add(c->bar, child_id[job],
				    COMPAT_NOT_RUN, 0, COMPAT_CLASS_SAME,
				    COMPAT_MEMTYPE_NONE,
				    COMPAT_NOT_RUN_DETAIL);
				continue;
			}
			out = child_outcome(c, (enum child_job)job, &ro, &rw);
			if (out == CHILD_FAILED || out < 0 ||
			    out >= (int)COMPAT_OUTCOME_COUNT)
				compat_add(c->bar, child_id[job],
				    COMPAT_ERRNO, ECHILD, cls,
				    COMPAT_MEMTYPE_NONE, "the child could not "
				    "be started, or did not exit normally");
			else
				compat_add(c->bar, child_id[job],
				    (enum compat_outcome)out, 0, cls,
				    COMPAT_MEMTYPE_NONE, NULL);
		}
	}
	compat_unmap(&ro);
	compat_unmap(&rw);
}
