/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the tests of the sysctl handlers of the knobs stand on: the sysctl
 * request of the kernel, a request that can be read from and written to
 * from here, the console that the kernel would print on, and the writes
 * and reads of a handler.
 */

#ifndef	_SYSCTL_FAKE_H_
#define	_SYSCTL_FAKE_H_

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "weird_common.h"

#define	CONSOLE_SIZE		4096
#define	OUT_SIZE		256

/*
 * The sysctl request of the kernel, as <sys/sysctl.h> defines it for the
 * kernel only.
 */
struct sysctl_oid;
struct thread;
struct sysctl_req {
	struct thread	*td;
	int		 lock;
	void		*oldptr;
	size_t		 oldlen;
	size_t		 oldidx;
	int		(*oldfunc)(struct sysctl_req *, const void *, size_t);
	const void	*newptr;
	size_t		 newlen;
	size_t		 newidx;
	int		(*newfunc)(struct sysctl_req *, void *, size_t);
	size_t		 validlen;
	int		 flags;
};

#define	SYSCTL_HANDLER_ARGS struct sysctl_oid *oidp __unused,		\
	void *arg1 __unused, intmax_t arg2 __unused,			\
	struct sysctl_req *req
int sysctl_handle_string(SYSCTL_HANDLER_ARGS);
int sysctl_handle_int(SYSCTL_HANDLER_ARGS);

#define	SYSCTL_IN(r, p, l)	((r)->newfunc)((r), (p), (l))
#define	SYSCTL_OUT(r, p, l)	((r)->oldfunc)((r), (p), (l))

#define	atomic_load_int(p)	__atomic_load_n((p), __ATOMIC_RELAXED)
#define	atomic_store_int(p, v)	__atomic_store_n((p), (v), __ATOMIC_RELAXED)

/* The console: what the kernel would print. */
static char console[CONSOLE_SIZE];

static __inline int
console_printf(const char *fmt, ...)
{
	va_list ap;
	size_t used;
	int n;

	used = strlen(console);
	va_start(ap, fmt);
	n = vsnprintf(console + used, sizeof(console) - used, fmt, ap);
	va_end(ap);
	return (n);
}

/* A request that can be read from and written to from here. */
struct fake_req {
	struct sysctl_req	req;		/* first: the handlers get this */
	int			fail_in;	/* SYSCTL_IN fails */
	int			overread;	/* SYSCTL_IN read past newlen */
	size_t			bytes_in;
	char			out[OUT_SIZE];
};

static __inline int
fake_in(struct sysctl_req *req, void *p, size_t l)
{
	struct fake_req *f = (struct fake_req *)req;

	if (f->fail_in)
		return (EFAULT);
	if (req->newidx > req->newlen || l > req->newlen - req->newidx) {
		f->overread++;
		return (EFAULT);
	}
	memcpy(p, (const char *)req->newptr + req->newidx, l);
	req->newidx += l;
	f->bytes_in += l;
	return (0);
}

static __inline int
fake_out(struct sysctl_req *req, const void *p, size_t l)
{
	struct fake_req *f = (struct fake_req *)req;

	if (l > req->oldlen - req->oldidx)
		return (ENOMEM);
	memcpy(f->out + req->oldidx, p, l);
	req->oldidx += l;
	return (0);
}

static __inline void
fake_init(struct fake_req *f)
{

	memset(f, 0, sizeof(*f));
	f->req.oldfunc = fake_out;
	f->req.newfunc = fake_in;
	f->req.oldptr = f->out;
	f->req.oldlen = sizeof(f->out);
}

int
sysctl_handle_string(SYSCTL_HANDLER_ARGS)
{

	(void)oidp;
	(void)arg2;
	return (SYSCTL_OUT(req, arg1, strlen(arg1) + 1));
}

int
sysctl_handle_int(SYSCTL_HANDLER_ARGS)
{

	(void)oidp;
	(void)arg1;
	(void)arg2;
	(void)req;
	return (0);
}

/*
 * A write of "len" bytes starting at "bytes" through a handler, the
 * request built so that the bytes end at an unreadable page: the handler
 * may read nothing past what it was given.
 */
typedef int (*handler_t)(SYSCTL_HANDLER_ARGS);

static __inline int
write_with(handler_t h, const void *bytes, size_t len, size_t idx,
    struct fake_req *f)
{
	struct weird_guard g;
	int error;

	weird_guard_alloc(&g, len == 0 ? 1 : len);
	memcpy(g.ptr, bytes, len);
	fake_init(f);
	f->req.newptr = g.ptr;
	f->req.newlen = len;
	f->req.newidx = idx;
	error = h(NULL, NULL, 0, &f->req);
	weird_guard_free(&g);
	return (error);
}

static __inline int
write_str(handler_t h, const char *word)
{
	struct fake_req f;

	return (write_with(h, word, strlen(word), 0, &f));
}

static __inline int
read_with(handler_t h, size_t oldlen, struct fake_req *f)
{

	fake_init(f);
	f->req.oldlen = oldlen;
	return (h(NULL, NULL, 0, &f->req));
}

/* The reference: a word is the whole write, any case, one trailing NUL ok. */
static __inline int
reference_known(const char *bytes, size_t len, int *value)
{
	static const struct {
		const char	*name;
		int		value;
	} words[] = { { "auto", PQ_VALUE_AUTO }, { "off", PQ_VALUE_OFF },
	    { "on", PQ_VALUE_ON } };
	size_t i, j, n;

	n = len;
	if (n > 0 && bytes[n - 1] == '\0')
		n--;
	for (i = 0; i < nitems(words); i++) {
		if (strlen(words[i].name) != n)
			continue;
		for (j = 0; j < n; j++)
			if ((bytes[j] | CASE_BIT) != words[i].name[j])
				break;
		if (j == n) {
			*value = words[i].value;
			return (1);
		}
	}
	return (0);
}

#endif	/* _SYSCTL_FAKE_H_ */
