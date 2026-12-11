/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The head every JSON document of the kit starts with, so that the result, the
 * list and the compatibility suite say who wrote them and where in one way.
 */

#ifndef _PCIEBENCH_REPORT_HEAD_H_
#define	_PCIEBENCH_REPORT_HEAD_H_

#include "jsonw.h"
#include "pciebench.h"

/* A selector as {"domain","bus","slot","function"}. */
void	report_write_sel(struct jsonw *w, const struct pcisel *sel);
/*
 * The members schema, tool, host and started, in an object that is open: the
 * schema name and version, the tool name and version (strings that parse as
 * numbers), and the host.
 */
void	report_write_head(struct jsonw *w, const char *schema_name,
	    const char *schema_version, const char *tool_name,
	    const char *tool_version, const struct hostinfo *h);

#endif	/* _PCIEBENCH_REPORT_HEAD_H_ */
