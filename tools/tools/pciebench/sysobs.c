/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <sys/types.h>
#include <sys/sysctl.h>

#include <errno.h>
#include <string.h>

#include "pciebench.h"

/* The sysctls of the pcie_device_mappings change, read after each run. */
static const struct {
	const char		*name;
	enum sysctl_kind	kind;
} watched[] = {
	{ "machdep.pcie_device_mappings.align_fixups", SYSCTL_KIND_U64 },
	{ "machdep.pcie_device_mappings.active", SYSCTL_KIND_BOOL },
	{ "machdep.pcie_device_mappings.enable", SYSCTL_KIND_STRING },
};

/* A value of one, four or eight bytes, as the kernel gives it. */
static bool
read_number(const char *name, uint64_t *out)
{
	uint64_t raw = 0;
	size_t len = sizeof(raw);
	uint8_t u8;
	uint32_t u32;

	if (sysctlbyname(name, &raw, &len, NULL, 0) != 0)
		return (false);
	switch (len) {
	case sizeof(u8):
		memcpy(&u8, &raw, sizeof(u8));
		*out = u8;
		return (true);
	case sizeof(u32):
		memcpy(&u32, &raw, sizeof(u32));
		*out = u32;
		return (true);
	case sizeof(raw):
		*out = raw;
		return (true);
	default:
		return (false);
	}
}

void
sysobs_run(struct bench *b)
{
	for (size_t i = 0; i < sizeof(watched) / sizeof(watched[0]); i++) {
		struct sysctl_obs *s = bench_sysctl(b, watched[i].name,
		    watched[i].kind);
		size_t n;

		if (s == NULL || s->nvalues >= RUNS_MAX)
			continue;
		n = s->nvalues;
		if (watched[i].kind == SYSCTL_KIND_STRING) {
			size_t len = sizeof(s->text[n]);

			if (sysctlbyname(watched[i].name, s->text[n], &len,
			    NULL, 0) != 0)
				continue;
		} else if (!read_number(watched[i].name, &s->num[n]))
			continue;
		s->available = true;
		s->nvalues++;
	}
}
