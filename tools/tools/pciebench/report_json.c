/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <string.h>

#include "jsonw.h"
#include "pciebench.h"
#include "stats.h"

static void
write_version(struct jsonw *w, const char *s)
{
	struct version v;

	version_parse(s, &v);
	version_write_json(w, &v);
}

static void
write_sel(struct jsonw *w, const struct pcisel *sel)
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

static void
write_head(struct jsonw *w, const char *schema_name,
    const char *schema_version, const struct hostinfo *h)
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
	jsonw_string(w, "pciebench");
	jsonw_key(w, "version");
	write_version(w, PCIEBENCH_VERSION);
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

static void
write_devices(struct jsonw *w, const struct devlist *dl,
    const struct options *o)
{

	jsonw_key(w, "devices");
	jsonw_array_begin(w);
	for (size_t i = 0; i < dl->n; i++) {
		const struct devinfo *d = &dl->dev[i];

		jsonw_object_begin(w);
		jsonw_key(w, "selector");
		write_sel(w, &d->sel);
		jsonw_key(w, "vendor");
		jsonw_u64(w, d->vendor);
		jsonw_key(w, "device");
		jsonw_u64(w, d->device);
		jsonw_key(w, "class");
		jsonw_u64(w, d->class);
		jsonw_key(w, "subclass");
		jsonw_u64(w, d->subclass);
		jsonw_key(w, "display");
		jsonw_bool(w, d->display);
		jsonw_key(w, "bars");
		jsonw_array_begin(w);
		for (size_t k = 0; k < d->nbar; k++) {
			jsonw_object_begin(w);
			jsonw_key(w, "reg");
			jsonw_u64(w, (uint64_t)d->bar[k].reg);
			jsonw_key(w, "prefetchable");
			jsonw_bool(w, d->bar[k].prefetchable);
			jsonw_key(w, "is64");
			jsonw_bool(w, d->bar[k].is64);
			jsonw_key(w, "enabled");
			jsonw_bool(w, d->bar[k].enabled);
			jsonw_key(w, "length");
			jsonw_u64(w, d->bar[k].length);
			jsonw_key(w, "skipped");
			jsonw_bool(w, bar_skipped(&d->bar[k], o->min_bar));
			jsonw_object_end(w);
		}
		jsonw_array_end(w);
		jsonw_object_end(w);
	}
	jsonw_array_end(w);
}

static void
write_measure(struct jsonw *w, const struct measure *m)
{
	struct stats s;

	jsonw_object_begin(w);
	jsonw_key(w, "id");
	jsonw_string(w, m->id);
	jsonw_key(w, "title");
	jsonw_string(w, m->title);
	jsonw_key(w, "role");
	jsonw_string(w, role_word(m->role));
	if (m->nvalues == 0) {
		jsonw_key(w, "available");
		jsonw_bool(w, false);
		jsonw_key(w, "reason_code");
		jsonw_string(w, unavailable_word(m->unavailable));
		jsonw_key(w, "reason");
		jsonw_string(w, m->reason);
		jsonw_object_end(w);
		return;
	}
	stats_summarize(m->values, m->nvalues, &s);
	jsonw_key(w, "available");
	jsonw_bool(w, true);
	jsonw_key(w, "unit");
	jsonw_string(w, m->unit);
	jsonw_key(w, "direction");
	jsonw_string(w, direction_word(m->direction));
	jsonw_key(w, "median");
	jsonw_double(w, s.median);
	jsonw_key(w, "min");
	jsonw_double(w, s.min);
	jsonw_key(w, "max");
	jsonw_double(w, s.max);
	jsonw_key(w, "spread");
	jsonw_double(w, s.spread);
	jsonw_key(w, "values");
	jsonw_array_begin(w);
	for (size_t i = 0; i < m->nvalues; i++)
		jsonw_double(w, m->values[i]);
	jsonw_array_end(w);
	jsonw_key(w, "failed_runs");
	jsonw_u64(w, m->nfailed);
	if (m->nfailed > 0) {
		jsonw_key(w, "last_failure");
		jsonw_string(w, m->reason);
	}
	jsonw_object_end(w);
}

static void
write_sysctl(struct jsonw *w, const struct sysctl_obs *s)
{

	jsonw_object_begin(w);
	jsonw_key(w, "name");
	jsonw_string(w, s->name);
	jsonw_key(w, "kind");
	jsonw_string(w, sysctl_kind_word(s->kind));
	jsonw_key(w, "available");
	jsonw_bool(w, s->available);
	jsonw_key(w, "values");
	jsonw_array_begin(w);
	for (size_t r = 0; r < s->nvalues; r++) {
		if (s->kind == SYSCTL_KIND_STRING)
			jsonw_string(w, s->text[r]);
		else if (s->kind == SYSCTL_KIND_BOOL)
			jsonw_bool(w, s->num[r] != 0);
		else
			jsonw_u64(w, s->num[r]);
	}
	jsonw_array_end(w);
	jsonw_object_end(w);
}

void
report_json(FILE *out, const struct bench *b, const struct options *o,
    const struct hostinfo *h)
{
	struct jsonw w;

	jsonw_init(&w, out);
	jsonw_object_begin(&w);
	write_head(&w, PCIEBENCH_SCHEMA_NAME, PCIEBENCH_SCHEMA_VERSION, h);
	jsonw_key(&w, "runs");
	jsonw_u64(&w, (uint64_t)o->runs);
	if (b->dropped > 0) {
		jsonw_key(&w, "dropped_values");
		jsonw_u64(&w, b->dropped);
	}
	jsonw_key(&w, "options");
	jsonw_object_begin(&w);
	jsonw_key(&w, "min_bar_size_bytes");
	jsonw_u64(&w, o->min_bar);
	jsonw_key(&w, "bar_span_bytes");
	jsonw_u64(&w, o->bar_span);
	jsonw_key(&w, "random_loads");
	jsonw_u64(&w, o->rand_loads);
	jsonw_key(&w, "cfg_passes");
	jsonw_u64(&w, (uint64_t)o->cfg_passes);
	jsonw_key(&w, "ram_bytes");
	jsonw_u64(&w, o->ram_bytes);
	jsonw_key(&w, "ram_copies");
	jsonw_u64(&w, (uint64_t)o->ram_copies);
	jsonw_key(&w, "exec_count");
	jsonw_u64(&w, (uint64_t)o->exec_count);
	jsonw_object_end(&w);
	write_devices(&w, &b->devs, o);
	jsonw_key(&w, "measures");
	jsonw_array_begin(&w);
	for (size_t i = 0; i < b->nm; i++)
		write_measure(&w, &b->m[i]);
	jsonw_array_end(&w);
	jsonw_key(&w, "mappings");
	jsonw_array_begin(&w);
	for (size_t i = 0; i < b->nmap; i++) {
		jsonw_object_begin(&w);
		jsonw_key(&w, "device");
		write_sel(&w, &b->map[i].sel);
		jsonw_key(&w, "reg");
		jsonw_u64(&w, (uint64_t)b->map[i].reg);
		jsonw_key(&w, "asked");
		jsonw_string(&w, b->map[i].asked);
		jsonw_key(&w, "access");
		jsonw_string(&w, map_access_word(b->map[i].access));
		jsonw_key(&w, "asked_value");
		jsonw_u64(&w, (uint64_t)b->map[i].asked_value);
		jsonw_key(&w, "granted");
		jsonw_string(&w, b->map[i].granted);
		jsonw_key(&w, "granted_value");
		jsonw_u64(&w, (uint64_t)b->map[i].granted_value);
		jsonw_object_end(&w);
	}
	jsonw_array_end(&w);
	jsonw_key(&w, "sysctls");
	jsonw_array_begin(&w);
	for (size_t i = 0; i < b->nsc; i++)
		write_sysctl(&w, &b->sc[i]);
	jsonw_array_end(&w);
	jsonw_object_end(&w);
	fputc('\n', out);
}

void
list_json(FILE *out, const struct devlist *dl, const struct options *o,
    const struct hostinfo *h)
{
	struct jsonw w;

	jsonw_init(&w, out);
	jsonw_object_begin(&w);
	write_head(&w, PCIEBENCH_LIST_SCHEMA_NAME,
	    PCIEBENCH_LIST_SCHEMA_VERSION, h);
	write_devices(&w, dl, o);
	jsonw_object_end(&w);
	fputc('\n', out);
}
