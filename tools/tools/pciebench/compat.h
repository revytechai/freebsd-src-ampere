/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The compatibility suite of the mappings of PCIe windows: what an application
 * that maps a window of a BAR observes, as words, row by row, so that the
 * observations of two kernels can be compared.  A row never says whether a
 * kernel is right; the comparison says whether two kernels agree.  The only way
 * the suite learns what attribute a mapping has is the one a program has: an
 * unaligned load is served by a mapping of Normal memory and refused by one of
 * Device memory, or, where the kernel counts the accesses it serves for the
 * program, counted.
 */

#ifndef _PCIEBENCH_COMPAT_H_
#define	_PCIEBENCH_COMPAT_H_

#include <stdio.h>

#include <sys/types.h>
#include <sys/pciio.h>

#include "pciebench.h"

/* The version of the document the suite writes, as a string. */
#define	COMPAT_SCHEMA_NAME	"pciebench.compat"
#define	COMPAT_SCHEMA_VERSION	"1.1.0"
#define	COMPAT_TOOL_NAME	"barcompat"
#define	COMPAT_TOOL_VERSION	"1.1.0"

#define	COMPAT_ID_MAX		64
#define	COMPAT_DETAIL_MAX	160
#define	COMPAT_WORD_MAX		40
/* The rows of one BAR and the BARs of one run. */
#define	COMPAT_ROWS_MAX		96
#define	COMPAT_BARS_MAX		16
/* The window every row uses: the last of the BAR, a superpage in size. */
#define	COMPAT_SPAN		(2ULL * 1024 * 1024)
/* The pages of a superpage, as the VM counts them. */
#define	COMPAT_PAGE_BYTES	4096

enum compat_outcome {
	COMPAT_OK,		/* the call or the access went through */
	COMPAT_SERVED,		/* a load that returned */
	COMPAT_SIGBUS,
	COMPAT_SIGSEGV,
	COMPAT_EFAULT,
	COMPAT_ERRNO,		/* another errno, named in the row */
	COMPAT_NOT_RUN,		/* a store that was not made, see the detail */
	COMPAT_UNCHANGED,
	COMPAT_CHANGED,
	COMPAT_NONE,		/* no superpage was made */
	COMPAT_PROMOTED,
	COMPAT_UNSUPPORTED,	/* the kernel does not say */
	COMPAT_OUTCOME_COUNT,	/* keep last */
};

/*
 * How the comparison of two kernels treats a row that differs: a difference is
 * a failure, or it is one that the next change of the series makes disappear,
 * or it is the word that a field of the request returns, which the series
 * documents as the attribute the mapping got.
 */
enum compat_class {
	COMPAT_CLASS_SAME,
	COMPAT_CLASS_UNTIL_EL0_FIXUP,
	COMPAT_CLASS_GRANTED_WORD,
	COMPAT_CLASS_COUNT,	/* keep last */
};

/* What the access of the row says the memory type of the mapping is. */
enum compat_memtype {
	COMPAT_MEMTYPE_NONE,	/* the row does not say */
	COMPAT_MEMTYPE_NORMAL,
	COMPAT_MEMTYPE_DEVICE,
	COMPAT_MEMTYPE_COUNT,	/* keep last */
};

struct compat_row {
	char			id[COMPAT_ID_MAX];
	enum compat_outcome	outcome;
	int			err;		/* with COMPAT_ERRNO */
	enum compat_class	cls;
	enum compat_memtype	memtype;
	char			word[COMPAT_WORD_MAX];	/* the word, if not the outcome's */
	char			detail[COMPAT_DETAIL_MAX];
};

/* One BAR: where it is, whether it was run, and what the rows said. */
struct compat_bar {
	struct pcisel		sel;
	int			reg;
	uint64_t		length;
	bool			run;
	char			why[COMPAT_DETAIL_MAX];	/* when it was not run */
	struct compat_row	row[COMPAT_ROWS_MAX];
	size_t			nrows;
};

/* What a run is asked to do on one BAR. */
struct compat_target {
	struct pcisel		sel;
	int			reg;
	uint64_t		length;
	bool			may_write;	/* a store into the last window */
};

struct compat_result {
	struct compat_bar	bar[COMPAT_BARS_MAX];
	size_t			nbars;
	bool			counter;	/* the kernel counts accesses served at EL0 */
};

/* The detail of a store row that was not run: why it was not. */
#define	COMPAT_NOT_RUN_DETAIL	"stores are made only into a BAR that " \
				"--allow-write names, through a mapping the " \
				"kernel gave a Device attribute"

/* The words of the enums, as the document and the text say them. */
const char	*compat_outcome_word(enum compat_outcome o);
const char	*compat_class_word(enum compat_class c);
const char	*compat_memtype_word(enum compat_memtype m);
/* The name of an errno that the suite meets, or "errno N". */
const char	*compat_errno_name(int err, char *buf, size_t len);
/* The word of a row: the outcome, or the name of its errno. */
const char	*compat_row_word(const struct compat_row *r, char *buf,
		    size_t len);
/* Did any BAR of the run run?  A run with none has nothing to test. */
bool	compat_any_run(const struct compat_result *r);
/* Print the document, and return the exit status of a run. */
int	compat_finish(const struct compat_result *r, const struct hostinfo *h,
	    bool json, FILE *out, FILE *err);

/* Give the last row a word of its own (a granted attribute is not an outcome). */
void	compat_word_last(struct compat_bar *bar, const char *word);
/* Add a row to a BAR; false if the room is full (the row is then lost). */
bool	compat_add(struct compat_bar *bar, const char *id,
	    enum compat_outcome outcome, int err, enum compat_class cls,
	    enum compat_memtype memtype, const char *detail);

/*
 * The rows of one BAR, appended to bar: the mappings, the loads and the stores
 * of each, the changes of protection, fork and lock, the superpage count, the
 * kernel reading into a window.  Stores are made only when t->may_write, and
 * only into a window whose mapping the kernel gave a Device attribute.
 */
void	compat_run_bar(int fd, const struct compat_target *t,
	    struct compat_bar *bar, bool counter);
/* Does the kernel count the accesses it serves for programs? */
bool	compat_have_counter(void);

void	compat_report_json(FILE *out, const struct compat_result *r,
	    const struct hostinfo *h);
void	compat_report_text(FILE *out, const struct compat_result *r);

#endif	/* _PCIEBENCH_COMPAT_H_ */
