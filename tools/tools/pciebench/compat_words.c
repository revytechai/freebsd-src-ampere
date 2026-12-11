/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The words of the compatibility suite: what each outcome, class and memory
 * type is called in the document and in the text, and the rows' own list.
 */

#include <sys/param.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "compat.h"

const char *
compat_outcome_word(enum compat_outcome o)
{
	static const char *const word[COMPAT_OUTCOME_COUNT] = {
		[COMPAT_OK] = "ok",
		[COMPAT_SERVED] = "served",
		[COMPAT_SIGBUS] = "sigbus",
		[COMPAT_SIGSEGV] = "sigsegv",
		[COMPAT_EFAULT] = "efault",
		[COMPAT_ERRNO] = "errno",
		[COMPAT_NOT_RUN] = "not run",
		[COMPAT_UNCHANGED] = "unchanged",
		[COMPAT_CHANGED] = "changed",
		[COMPAT_NONE] = "none",
		[COMPAT_PROMOTED] = "promoted",
		[COMPAT_UNSUPPORTED] = "unsupported",
	};

	return ((unsigned)o < COMPAT_OUTCOME_COUNT ? word[o] : "invalid");
}

const char *
compat_class_word(enum compat_class c)
{
	static const char *const word[COMPAT_CLASS_COUNT] = {
		[COMPAT_CLASS_SAME] = "same",
		[COMPAT_CLASS_UNTIL_EL0_FIXUP] = "until the EL0 fixup",
		[COMPAT_CLASS_GRANTED_WORD] = "granted word",
	};

	return ((unsigned)c < COMPAT_CLASS_COUNT ? word[c] : "invalid");
}

const char *
compat_memtype_word(enum compat_memtype m)
{
	static const char *const word[COMPAT_MEMTYPE_COUNT] = {
		[COMPAT_MEMTYPE_NONE] = "none",
		[COMPAT_MEMTYPE_NORMAL] = "normal",
		[COMPAT_MEMTYPE_DEVICE] = "device",
	};

	return ((unsigned)m < COMPAT_MEMTYPE_COUNT ? word[m] : "invalid");
}

const char *
compat_errno_name(int err, char *buf, size_t len)
{
	static const struct {
		int		err;
		const char	*name;
	} names[] = {
		{ EPERM, "EPERM" }, { ENOENT, "ENOENT" }, { EIO, "EIO" },
		{ ENXIO, "ENXIO" }, { EBADF, "EBADF" }, { ENOMEM, "ENOMEM" },
		{ EACCES, "EACCES" }, { EFAULT, "EFAULT" }, { EBUSY, "EBUSY" },
		{ EEXIST, "EEXIST" }, { EINVAL, "EINVAL" },
		{ ENOTTY, "ENOTTY" }, { ENOSPC, "ENOSPC" },
		{ EOPNOTSUPP, "EOPNOTSUPP" },
	};

	for (size_t i = 0; i < nitems(names); i++)
		if (names[i].err == err)
			return (names[i].name);
	snprintf(buf, len, "errno %d", err);
	return (buf);
}

const char *
compat_row_word(const struct compat_row *r, char *buf, size_t len)
{

	if (r->word[0] != '\0')
		return (r->word);
	if (r->outcome == COMPAT_ERRNO)
		return (compat_errno_name(r->err, buf, len));
	return (compat_outcome_word(r->outcome));
}

bool
compat_add(struct compat_bar *bar, const char *id, enum compat_outcome outcome,
    int err, enum compat_class cls, enum compat_memtype memtype,
    const char *detail)
{
	struct compat_row *r;

	if (bar->nrows == nitems(bar->row))
		return (false);
	r = &bar->row[bar->nrows++];
	*r = (struct compat_row){ .outcome = outcome, .err = err, .cls = cls,
	    .memtype = memtype };
	strlcpy(r->id, id, sizeof(r->id));
	if (detail != NULL)
		strlcpy(r->detail, detail, sizeof(r->detail));
	return (true);
}

void
compat_word_last(struct compat_bar *bar, const char *word)
{

	if (bar->nrows > 0)
		strlcpy(bar->row[bar->nrows - 1].word, word,
		    sizeof(bar->row[0].word));
}

bool
compat_any_run(const struct compat_result *r)
{

	for (size_t i = 0; i < r->nbars; i++)
		if (r->bar[i].run && r->bar[i].nrows > 0)
			return (true);
	return (false);
}
