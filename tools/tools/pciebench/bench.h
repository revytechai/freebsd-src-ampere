/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The model every presentation reads: the measures with one value per run,
 * the mappings that the kernel granted, the sysctls seen after each run.  The
 * text report and the JSON are both written from it.
 */

#ifndef _PCIEBENCH_BENCH_H_
#define	_PCIEBENCH_BENCH_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "devlist.h"

/* The most runs one invocation takes. */
#define	RUNS_MAX		64
#define	MEASURE_ID_MAX		96
#define	MEASURE_TITLE_MAX	128
#define	MEASURE_UNIT_MAX	16
#define	REASON_MAX		160
#define	SYSCTL_NAME_MAX		96
#define	SYSCTL_TEXT_MAX		64

/* What a measure is for: the thing under test, or a control that must hold. */
enum measure_role {
	ROLE_PROBE,
	ROLE_CONTROL,
};

/* Which way is better, so that a comparison can say worse or better. */
enum measure_direction {
	DIR_HIGHER_IS_BETTER,
	DIR_LOWER_IS_BETTER,
};

/* Why a measure has no value: a code for a program, a sentence for a person. */
enum unavailable_code {
	UNAVAILABLE_NONE = 0,
	UNAVAILABLE_NO_DEVICE,		/* nothing of this kind on the machine */
	UNAVAILABLE_MAP_REFUSED,	/* the kernel refused the mapping */
	UNAVAILABLE_NOT_READABLE,	/* the device is not in a state to read */
	UNAVAILABLE_TOO_SMALL,		/* the BAR is smaller than the span */
	UNAVAILABLE_SKIPPED,		/* switched off by an option */
	UNAVAILABLE_ERROR,		/* a call failed */
	UNAVAILABLE_NOT_COLD,		/* the window was read before */
	UNAVAILABLE_NOT_WRITABLE,	/* the BAR is not a window to write */
	UNAVAILABLE_FAULTED,		/* a store or a load faulted */
	UNAVAILABLE_COUNT,		/* the number of codes: keep last */
};

struct measure {
	char			id[MEASURE_ID_MAX];
	char			title[MEASURE_TITLE_MAX];
	char			unit[MEASURE_UNIT_MAX];
	enum measure_role	role;
	enum measure_direction	direction;
	double			values[RUNS_MAX];
	size_t			nvalues;
	enum unavailable_code	unavailable;
	char			reason[REASON_MAX];
	size_t			nfailed;	/* runs with no value, after some had */
};

/* Whether a mapping can be written through: the kernel keys its attribute on it. */
enum map_access {
	MAP_ACCESS_READ_ONLY,
	MAP_ACCESS_READ_WRITE,
	MAP_ACCESS_COUNT,		/* the number of accesses: keep last */
};

/* What the kernel granted for a mapping that was asked for as an attribute. */
struct mapping {
	struct pcisel	sel;
	int		reg;
	enum map_access	access;
	char		asked[MEASURE_UNIT_MAX];
	int		asked_value;
	int		granted_value;
	char		granted[MEASURE_TITLE_MAX];
};

enum sysctl_kind {
	SYSCTL_KIND_U64,
	SYSCTL_KIND_BOOL,
	SYSCTL_KIND_STRING,
};

/* A sysctl read after each run; a run it could not be read in is not there. */
struct sysctl_obs {
	char			name[SYSCTL_NAME_MAX];
	enum sysctl_kind	kind;
	bool			available;
	size_t			nvalues;
	uint64_t		num[RUNS_MAX];	/* u64 and bool */
	char			text[RUNS_MAX][SYSCTL_TEXT_MAX];
};

/* A BAR of a device: for the places a run has found it must not write to. */
struct bar_ref {
	struct pcisel		sel;
	int			reg;
	enum unavailable_code	code;		/* why no more is written */
	char			reason[REASON_MAX];
};

/* The most BARs that one invocation may be allowed to write to. */
#define	WRITE_TARGETS_MAX	8

struct bench {
	struct measure	*m;
	size_t		nm;
	size_t		cap;
	struct mapping	*map;
	size_t		nmap;
	size_t		mapcap;
	struct sysctl_obs	*sc;
	size_t		nsc;
	size_t		sccap;
	size_t		dropped;	/* values that could not be kept */
	int		run;	/* the run in progress, counted from 0 */
	int		runs;
	struct devlist	devs;
	struct bar_ref	stopped[WRITE_TARGETS_MAX];	/* no more writes here */
	size_t		nstopped;
};

void	bench_init(struct bench *b, int runs);
void	bench_free(struct bench *b);
/* Add one value of a measure; the first value creates it. */
void	bench_add(struct bench *b, const char *id, const char *title,
	    const char *unit, enum measure_role role,
	    enum measure_direction direction, double value);
/* A measure that has no value, and why. */
void	bench_unavailable(struct bench *b, const char *id, const char *title,
	    enum unavailable_code code, const char *reason);
void	bench_add_mapping(struct bench *b, const struct mapping *m);
struct sysctl_obs	*bench_sysctl(struct bench *b, const char *name,
	    enum sysctl_kind kind);
const char	*unavailable_word(enum unavailable_code c);
const char	*role_word(enum measure_role r);
/* The word of an access in the report: "read-only", "read-write". */
const char	*map_access_word(enum map_access a);
const char	*direction_word(enum measure_direction d);
const char	*sysctl_kind_word(enum sysctl_kind k);
/* Monotonic time in nanoseconds. */
uint64_t	now_ns(void);
/*
 * Add the rate of units done between two times as a value of a measure; a
 * clock that did not advance is no measurement, and the measure says so.
 */
void	bench_add_rate(struct bench *b, const char *id, const char *title,
	    const char *unit, enum measure_role role, double units,
	    uint64_t t0, uint64_t t1);

#endif	/* _PCIEBENCH_BENCH_H_ */
