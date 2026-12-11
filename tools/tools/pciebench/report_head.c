/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The head every JSON document of the kit starts with, and a selector.
 */

#include "report_head.h"
#include "version.h"

static void
write_version(struct jsonw *w, const char *s)
{
	struct version v;

	version_parse(s, &v);
	version_write_json(w, &v);
}

void
report_write_sel(struct jsonw *w, const struct pcisel *sel)
{

	jsonw_object_begin(w);
	jsonw_key(w, "domain");
	jsonw_u64(w, sel->pc_domain);
	jsonw_key(w, "bus");
	jsonw_u64(w, sel->pc_bus);
	jsonw_key(w, "slot");
	jsonw_u64(w, sel->pc_dev);
	jsonw_key(w, "function");
	jsonw_u64(w, sel->pc_func);
	jsonw_object_end(w);
}

void
report_write_head(struct jsonw *w, const char *schema_name,
    const char *schema_version, const char *tool_name,
    const char *tool_version, const struct hostinfo *h)
{

	jsonw_key(w, "schema");
	jsonw_object_begin(w);
	jsonw_key(w, "name");
	jsonw_string(w, schema_name);
	jsonw_key(w, "version");
	write_version(w, schema_version);
	jsonw_object_end(w);
	jsonw_key(w, "tool");
	jsonw_object_begin(w);
	jsonw_key(w, "name");
	jsonw_string(w, tool_name);
	jsonw_key(w, "version");
	write_version(w, tool_version);
	jsonw_object_end(w);
	jsonw_key(w, "host");
	jsonw_object_begin(w);
	jsonw_key(w, "hostname");
	jsonw_string(w, h->hostname);
	jsonw_key(w, "machine");
	jsonw_string(w, h->machine);
	jsonw_key(w, "os_release");
	jsonw_string(w, h->osrelease);
	jsonw_key(w, "kernel_ident");
	jsonw_string(w, h->kern_ident);
	jsonw_key(w, "kernel_version");
	jsonw_string(w, h->kern_version);
	jsonw_key(w, "ncpu");
	jsonw_u64(w, (uint64_t)h->ncpu);
	jsonw_object_end(w);
	jsonw_key(w, "started");
	jsonw_string(w, h->started);
}
