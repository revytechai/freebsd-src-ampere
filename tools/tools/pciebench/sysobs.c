/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <sys/types.h>
#include <sys/sysctl.h>

#include <sys/param.h>

#include <errno.h>
#include <string.h>

#include "pciebench.h"
#include "shared/seriesnames.h"
#include "shared/sysnum.h"

/*
 * The sysctls of the pcie_device_mappings change, read after each run: under
 * hw.pci.device_mappings where the layer is platform-independent, under
 * machdep.pcie_device_mappings where it was not.  align_fixups and ecam_read
 * exist only on some architectures; a name that is on neither is "not
 * present", not an error.
 */
static const struct {
	const char		*suffix;
	enum sysctl_kind	kind;
} watched[] = {
	{ "align_fixups", SYSCTL_KIND_U64 },
	{ "active", SYSCTL_KIND_BOOL },
	{ "enable", SYSCTL_KIND_STRING },
	{ "ecam_read", SYSCTL_KIND_STRING },
	{ "kept_ranges", SYSCTL_KIND_U64 },
};

static bool
sysctl_exists(const char *name)
{
	size_t len = 0;

	return (sysctlbyname(name, NULL, &len, NULL, 0) == 0);
}

static bool
read_number(const char *name, uint64_t *out)
{
	uint64_t raw = 0;
	size_t len = sizeof(raw);

	if (sysctlbyname(name, &raw, &len, NULL, 0) != 0)
		return (false);
	return (sysctl_number(&raw, len, out));
}

void
sysobs_run(struct bench *b)
{
	for (size_t i = 0; i < nitems(watched); i++) {
		char name[SYSCTL_NAME_MAX];
		struct sysctl_obs *s;
		size_t n;

		/* The name the kernel has; when it has none, the new one, absent. */
		if (series_first(name, sizeof(name), watched[i].suffix,
		    sysctl_exists) < 0 && !series_name(name, sizeof(name), 0,
		    watched[i].suffix))
			continue;
		s = bench_sysctl(b, name, watched[i].kind);
		if (s == NULL || s->nvalues >= RUNS_MAX)
			continue;
		n = s->nvalues;
		if (watched[i].kind == SYSCTL_KIND_STRING) {
			size_t len = sizeof(s->text[n]);

			if (sysctlbyname(name, s->text[n], &len, NULL, 0) != 0)
				continue;
		} else if (!read_number(name, &s->num[n]))
			continue;
		s->available = true;
		s->nvalues++;
	}
}
