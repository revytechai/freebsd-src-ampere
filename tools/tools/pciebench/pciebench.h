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

#include <sys/types.h>

#ifndef __aarch64__
#include <vm/vm.h>		/* vm_memattr_t, for the macros of machine/vm.h on x86 */
#endif
#include <machine/vm.h>

#include "bench.h"
#include "shared/units.h"
#include "shared/window.h"
#include "version.h"

/* The attributes that user mappings are asked for are the kernel's own. */
#ifndef VM_MEMATTR_WRITE_COMBINING
#ifdef __aarch64__
#define	VM_MEMATTR_WRITE_COMBINING	VM_MEMATTR_WRITE_THROUGH
#else
#error "pciebench needs VM_MEMATTR_WRITE_COMBINING from <machine/vm.h>"
#endif
#endif

/* The version of the tool and of the schema of its JSON, as strings. */
#define	PCIEBENCH_VERSION	"1.0.0"
#define	PCIEBENCH_SCHEMA_NAME	"pciebench.result"
#define	PCIEBENCH_SCHEMA_VERSION	"2.3.0"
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
enum stream_pass {
	STREAM_PASS_FIRST,
	STREAM_PASS_SECOND,
	STREAM_PASS_COUNT,		/* the number of passes: keep last */
};
#define	STREAM_PASSES		STREAM_PASS_COUNT

/* The bytes of configuration space that every PCI function has. */
#define	CFG_SPACE_BYTES		256

/* A BAR that --allow-write names: the device and its BAR register. */
struct write_target {
	struct pcisel	sel;
	int		reg;
};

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
	struct write_target allow[WRITE_TARGETS_MAX];	/* --allow-write */
	size_t		nallow;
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

/* The id of a measure of one attribute of one BAR: bar.pciSEL.regN.TAG.NAME. */
void	bar_measure_id(char *buf, size_t len, const char *selstr, int reg,
	    const char *tag, const char *name);
/* The request flags that make a mapping of this access; 0 is read-only. */
int	bar_access_flags(enum map_access access);
/* One PCIOCBARMMAP request; 0, or -1 with errno.  flags 0 is read-only. */
int	bar_mmap(int fd, const struct pcisel *sel, int reg, int flags,
	    int memattr, struct pci_bar_mmap *pbm);
/*
 * The constant of the Device mapping of a bulk window is not in every installed
 * header, so it is given here as the kernel has it.
 */
#if defined(__aarch64__) && !defined(VM_MEMATTR_DEVICE_BULK)
#define	VM_MEMATTR_DEVICE_BULK	6
#endif
/*
 * The attribute that the write test asks for itself: uncached and
 * non-gathering.  Device on arm64, the uncacheable attribute on x86.
 */
#ifdef __aarch64__
#define	BAR_MEMATTR_DEVICE	VM_MEMATTR_DEVICE
#else
#define	BAR_MEMATTR_DEVICE	VM_MEMATTR_UNCACHEABLE
#endif
/* Is this one of the Device attributes (the only ones a store may go through)? */
bool	bar_attr_is_device(int memattr);
/*
 * The attributes that a mapping that cannot write is asked for, in the order
 * they are read; the row of a mapping that can write is not one of them, and
 * is never written through.
 */
size_t	bar_read_only_attr_count(void);
const char	*bar_attr_tag(size_t attr);
int	bar_attr_value(size_t attr);
/*
 * Stores into BARs, only for a BAR that --allow-write names (barwrite.c).
 * write_target_parse reads "domain:bus:slot:function:register".
 */
bool	write_target_parse(const char *arg, struct write_target *t);
bool	write_target_allowed(const struct options *o, const struct pcisel *sel,
	    int reg);
bool	write_guarded(void (*fn)(void *), void *arg, uintptr_t *addr);
/*
 * The write test of one BAR of a display device that the caller allowed;
 * refusal says why nothing may be written, or is NULL.
 */
void	bar_write_run(struct bench *b, int fd, const struct options *o,
	    const struct devinfo *di, const struct bar *bar,
	    const char *refusal);
/* Say, for each --allow-write target, that it names no BAR that was found. */
void	bar_write_unmatched(struct bench *b, const struct options *o);
/* Is a read of a BAR of this device safe?  If not, why, as a sentence. */
bool	bar_readable(int fd, const struct pcisel *sel, char *why, size_t len);
void	cfg_run(struct bench *b, int fd, const struct options *o);
void	bar_run(struct bench *b, int fd, const struct options *o);
void	ctl_run(struct bench *b, const struct options *o);
void	sysobs_run(struct bench *b);
/* The word of a pass in the id of its measure: "first", "second". */
const char	*stream_pass_word(enum stream_pass pass);
/*
 * The measures of one window through one mapping: both passes of the stream
 * and the random latency after them.  span is a power of two.  A first pass
 * over a window that was read before is not cold, and is not recorded.
 */
void	bar_measure_window(struct bench *b, const char *selstr, int reg,
	    const char *tag, const volatile uint64_t *p, uint64_t span,
	    uint64_t rand_loads, bool first_is_cold);
/* The tag of the row of a mapping that can write, in the ids of its measures. */
#define	COPY_TAG	"rw"
/* Does the mapping hold the last window of the BAR, of this span (barwindow.c)? */
bool	bar_map_holds_window(const struct pci_bar_mmap *pbm,
	    const struct bar *bar, uint64_t span);
/* What to add to the reason of a refused mapping: " (run as root)" or "". */
const char	*bar_refusal_hint(int err);
/* The signal a guarded call took, or 0 (guard.c). */
int	guard_last_signal(void);
/*
 * After a window was written through a mapping that can write: map it again,
 * read-only, and record whether it holds what was written (baralias.c).
 */
void	bar_alias_check(struct bench *b, int fd, const struct devinfo *di,
	    const struct bar *bar, uint64_t span, const char *selstr,
	    const char *tag, uint64_t seed);
/*
 * The copies of the C library into the last window of a BAR, through a mapping
 * that can write and that the kernel gave a Device attribute (barcopy.c); the
 * mark says why none was made.
 */
void	bar_copy_run(struct bench *b, int fd, const struct devinfo *di,
	    const struct bar *bar, uint64_t span, const char *selstr);
void	bar_copy_mark(struct bench *b, const char *selstr, int reg,
	    enum unavailable_code code, const char *why);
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
