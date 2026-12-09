/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <sys/param.h>
#include <sys/sysctl.h>
#include <sys/utsname.h>

#include <errno.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "pciebench.h"

static void
sysctl_string(const char *name, char *buf, size_t len)
{
	size_t n = len;

	buf[0] = '\0';
	/* A string longer than the buffer is kept as far as it goes (ENOMEM). */
	if (sysctlbyname(name, buf, &n, NULL, 0) != 0 && errno != ENOMEM)
		buf[0] = '\0';
	buf[len - 1] = '\0';
	/* The kernel version ends in a newline. */
	buf[strcspn(buf, "\n")] = '\0';
}

void
hostinfo_read(struct hostinfo *h)
{
	struct utsname u;
	time_t now = time(NULL);
	struct tm tm;
	size_t len = sizeof(h->ncpu);

	memset(h, 0, sizeof(*h));
	gethostname(h->hostname, sizeof(h->hostname) - 1);
	if (uname(&u) == 0) {
		strlcpy(h->machine, u.machine, sizeof(h->machine));
		strlcpy(h->osrelease, u.release, sizeof(h->osrelease));
	}
	sysctl_string("kern.ident", h->kern_ident, sizeof(h->kern_ident));
	sysctl_string("kern.version", h->kern_version,
	    sizeof(h->kern_version));
	if (sysctlbyname("hw.ncpu", &h->ncpu, &len, NULL, 0) != 0)
		h->ncpu = 0;
	gmtime_r(&now, &tm);
	strftime(h->started, sizeof(h->started), "%Y-%m-%dT%H:%M:%SZ", &tm);
}
