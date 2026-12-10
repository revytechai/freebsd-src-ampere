/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The options of a run, the measures, and the presentations.  Nothing here
 * writes to a device: every measure reads.
 */

#ifndef _PCIEBENCH_PCIEBENCH_H_
#define	_PCIEBENCH_PCIEBENCH_H_

#include <stdio.h>

#include "bench.h"
#include "shared/units.h"
#include "version.h"

/* The version of the tool and of the schema of its JSON, as strings. */
#define	PCIEBENCH_VERSION	"1.0.0"
#define	PCIEBENCH_SCHEMA_NAME	"pciebench.result"
#define	PCIEBENCH_SCHEMA_VERSION	"2.0.0"
#define	PCIEBENCH_LIST_SCHEMA_NAME	"pciebench.list"
#define	PCIEBENCH_LIST_SCHEMA_VERSION	"1.1.0"

/* The defaults of the options; each is the value --help states. */
#define	DEFAULT_RUNS		5
#define	DEFAULT_BAR_SPAN_MIB	16
#define	DEFAULT_RAND_LOADS	(1ULL << 17)
#define	DEFAULT_MIN_BAR_MIB	64
#define	DEFAULT_CFG_PASSES	8
#define	DEFAULT_RAM_MIB		256
#define	DEFAULT_RAM_COPIES	4
#define	DEFAULT_EXEC_COUNT	300

/*
 * A window of a BAR is read twice, one pass after the other: the first pass
 * finds the window cold, the second finds what the first left warm.
 */
#define	STREAM_PASSES		2
enum stream_pass {
	STREAM_PASS_FIRST,
	STREAM_PASS_SECOND,
};

/* The bytes of configuration space that every PCI function has. */
#define	CFG_SPACE_BYTES		256

struct options {
	int		runs;
	uint64_t	bar_span;	/* bytes read of a BAR, a power of two */
	uint64_t	rand_loads;
	uint64_t	min_bar;	/* bytes: a smaller BAR is not read */
	int		cfg_passes;
	uint64_t	ram_bytes;
	int		ram_copies;
	int		exec_count;
	bool		do_cfg;
	bool		do_bar;
	bool		do_ram;
	bool		do_exec;
	bool		have_dev;
	struct pcisel	dev;		/* with --device: only this one */
	bool		json;
	bool		list;
};

struct hostinfo {
	char	hostname[256];
	char	machine[64];
	char	osrelease[64];
	char	kern_ident[64];
	char	kern_version[1024];
	int	ncpu;
	char	started[32];	/* ISO 8601, UTC */
};

/* Is a read of a BAR of this device safe?  If not, why, as a sentence. */
bool	bar_readable(int fd, const struct pcisel *sel, char *why, size_t len);
void	cfg_run(struct bench *b, int fd, const struct options *o);
void	bar_run(struct bench *b, int fd, const struct options *o);
void	ctl_run(struct bench *b, const struct options *o);
void	sysobs_run(struct bench *b);
/* The word of a pass in the id of its measure: "first", "second". */
const char	*stream_pass_word(enum stream_pass pass);
/*
 * The window of a BAR that one attribute reads in one run: every attribute of
 * every run has a window of its own, so that each first pass is cold.
 */
uint64_t	bar_window_index(uint64_t run, size_t attr, size_t nattrs,
	    uint64_t nwin);
/*
 * Is the window of this attribute in this run one that no earlier run or
 * attribute has read: the windows are taken in turn, and none is left once
 * runs times attributes have used them all.
 */
bool	bar_window_fresh(uint64_t run, size_t attr, size_t nattrs,
	    uint64_t nwin);
/*
 * The measures of one window through one mapping: both passes of the stream
 * and the random latency after them.  span is a power of two.  A first pass
 * over a window that was read before is not cold, and is not recorded.
 */
void	bar_measure_window(struct bench *b, const char *selstr, int reg,
	    const char *tag, const volatile uint64_t *p, uint64_t span,
	    uint64_t rand_loads, bool first_is_cold);
/* The name the tool gives a memory attribute value (the kernel's own names). */
const char	*memattr_name(int value);
void	hostinfo_read(struct hostinfo *h);
void	report_text(FILE *out, const struct bench *b, const struct options *o,
	    const struct hostinfo *h);
void	report_json(FILE *out, const struct bench *b, const struct options *o,
	    const struct hostinfo *h);
/* A size in the largest unit that holds it whole, "256 KiB". */
#define	SIZE_TEXT_MAX	32
void	size_format(uint64_t bytes, char *buf, size_t len);
void	list_text(FILE *out, const struct devlist *dl, const struct options *o);
void	list_json(FILE *out, const struct devlist *dl, const struct options *o,
	    const struct hostinfo *h);

#endif	/* _PCIEBENCH_PCIEBENCH_H_ */
