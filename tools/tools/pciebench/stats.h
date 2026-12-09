/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Statistics of the runs of one measure: the median and the spread.  The
 * spread is the range, the largest value less the smallest: two medians that
 * differ by less than it are not told apart.
 */

#ifndef _PCIEBENCH_STATS_H_
#define	_PCIEBENCH_STATS_H_

#include <stddef.h>

struct stats {
	size_t	n;		/* the number of values summarised */
	double	median;		/* the middle value; for an even n, the mean of two */
	double	min;
	double	max;
	double	spread;		/* max less min */
};

/* Summarise n values; the values are not changed.  n of 0 gives all zero. */
void	stats_summarize(const double *values, size_t n, struct stats *out);

#endif	/* _PCIEBENCH_STATS_H_ */
