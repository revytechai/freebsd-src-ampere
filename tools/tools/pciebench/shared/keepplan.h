/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Whether a run of the kernel module keeps the range of the BAR it maps: the
 * word of the input, and the plan that follows from what the caller asked and
 * what the kernel can do.  A kept range is the driver's way of telling the
 * kernel that the mappings of a window are to be as the driver asks; with it
 * the module measures the kernel's plumbing with the attributes that were
 * asked for.  The module and its test use the same code.
 */

#ifndef _PCIEBENCH_KEEPPLAN_H_
#define	_PCIEBENCH_KEEPPLAN_H_

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#else
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#endif

/* The input: whether the range of the BAR is kept for the run. */
enum pb_keep {
	PB_KEEP_OFF,
	PB_KEEP_ON,
};

/* The words of the input, in the order of the enum, as keep_values says. */
#define	PB_KEEP_VALUES		"off on"
#define	PB_KEEP_WORD_MAX	8
#define	PB_KEEP_ABSENT_STATUS	"refused: this kernel has no kept ranges; " \
				"set keep to off to run without them"

struct pb_keep_plan {
	bool		do_keep;	/* keep the range around the mappings */
	const char	*refusal;	/* why the run is refused, or NULL */
};

static inline const char *
pb_keep_word(enum pb_keep k)
{

	return (k == PB_KEEP_ON ? "on" : "off");
}

/* The input of a word; false for any other text. */
static inline bool
pb_keep_parse(const char *text, enum pb_keep *out)
{

	if (strcmp(text, "off") == 0)
		*out = PB_KEEP_OFF;
	else if (strcmp(text, "on") == 0)
		*out = PB_KEEP_ON;
	else
		return (false);
	return (true);
}

/*
 * What a run does: keep the range when asked and the kernel has kept ranges;
 * refuse when it is asked and the kernel has none (a base kernel), because the
 * run would not measure what was asked for.
 */
static inline struct pb_keep_plan
pb_keep_plan(bool have_keep, enum pb_keep asked)
{
	struct pb_keep_plan plan = { .do_keep = false, .refusal = NULL };

	if (asked == PB_KEEP_OFF)
		return (plan);
	if (!have_keep) {
		plan.refusal = PB_KEEP_ABSENT_STATUS;
		return (plan);
	}
	plan.do_keep = true;
	return (plan);
}

#endif	/* _PCIEBENCH_KEEPPLAN_H_ */
