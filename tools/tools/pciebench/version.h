/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * One parser and one formatter of every version the tool exposes, its own, the
 * schema's and what it reads: the string and the parts as integers, so no
 * consumer splits a string to compare versions.
 */

#ifndef _PCIEBENCH_VERSION_H_
#define	_PCIEBENCH_VERSION_H_

#include <stdbool.h>
#include <stdint.h>

#include "jsonw.h"

/* The longest string that is parsed; a longer one is not available. */
#define	VERSION_STRING_MAX	256
/* The longest suffix that is kept ("-rc1", "+build5"). */
#define	VERSION_SUFFIX_MAX	64

enum version_status {
	VERSION_OK = 0,
	VERSION_TOO_LONG,	/* longer than VERSION_STRING_MAX - 1 */
	VERSION_NOT_NUMERIC,	/* not N, N.N or N.N.N, then an optional suffix */
	VERSION_PART_TOO_WIDE,	/* a part over 32 bits */
};

struct version {
	enum version_status	status;
	char			string[VERSION_STRING_MAX];
	uint32_t		major;
	uint32_t		minor;
	uint32_t		patch;
	char			suffix[VERSION_SUFFIX_MAX];
};

/* Parse; true if status is VERSION_OK.  The parts of a failure read 0. */
bool		version_parse(const char *s, struct version *v);
const char	*version_status_word(enum version_status s);
/*
 * The JSON of a version: {"string","major","minor","patch"[,"suffix"]}, or
 * {"string","available":false,"reason"} when it was not parsed.
 */
void		version_write_json(struct jsonw *w, const struct version *v);

#endif	/* _PCIEBENCH_VERSION_H_ */
