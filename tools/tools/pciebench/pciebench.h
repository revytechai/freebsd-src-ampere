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
#include "version.h"

/* The version of the tool and of the schema of its JSON, as strings. */
#define	PCIEBENCH_VERSION	"1.0.0"
#define	PCIEBENCH_SCHEMA_NAME	"pciebench.result"
#define	PCIEBENCH_SCHEMA_VERSION	"1.0.0"
#define	PCIEBENCH_LIST_SCHEMA_NAME	"pciebench.list"
#define	PCIEBENCH_LIST_SCHEMA_VERSION	"1.0.0"

/* The defaults of the options; each is the value --help states. */
#define	DEFAULT_RUNS		5
#define	DEFAULT_BAR_SPAN_MIB	16
#define	DEFAULT_RAND_LOADS	(1ULL << 17)
#define	DEFAULT_CFG_PASSES	8
#define	DEFAULT_RAM_MIB		256
#define	DEFAULT_RAM_COPIES	4
#define	DEFAULT_EXEC_COUNT	300

#define	BYTES_PER_MIB		(1024ULL * 1024ULL)
#define	NS_PER_SEC		1000000000.0
/* The bytes of configuration space that every PCI function has. */
#define	CFG_SPACE_BYTES		256

struct options {
	int		runs;
	uint64_t	bar_span;	/* bytes read of a BAR, a power of two */
	uint64_t	rand_loads;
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

/* The attributes a user mapping of a BAR is asked for. */
enum bar_attr {
	BAR_ATTR_WRITE_COMBINING,
	BAR_ATTR_UNCACHEABLE,
	BAR_ATTR_COUNT,
};

struct hostinfo {
	char	hostname[256];
	char	machine[64];
	char	osrelease[64];
	char	kern_ident[64];
	char	kern_version[256];
	int	ncpu;
	char	started[32];	/* ISO 8601, UTC */
};

/* Is a read of a BAR of this device safe?  If not, why, as a sentence. */
bool	bar_readable(int fd, const struct pcisel *sel, char *why, size_t len);
void	cfg_run(struct bench *b, int fd, const struct options *o);
void	bar_run(struct bench *b, int fd, const struct options *o);
void	ctl_run(struct bench *b, const struct options *o);
void	sysobs_run(struct bench *b);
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
void	list_text(FILE *out, const struct devlist *dl);
void	list_json(FILE *out, const struct devlist *dl, const struct hostinfo *h);

#endif	/* _PCIEBENCH_PCIEBENCH_H_ */
