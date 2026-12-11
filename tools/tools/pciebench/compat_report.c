/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The presentations of the compatibility suite: one JSON document (schema
 * pciebench.compat) and a table of the rows.  Both are written from the result.
 */

#include <stdlib.h>
#include <string.h>

#include "compat.h"
#include "shared/selector.h"
#include "jsonw.h"
#include "report_head.h"

static void
write_row(struct jsonw *w, const struct compat_row *r)
{
	char buf[COMPAT_WORD_MAX];

	jsonw_object_begin(w);
	jsonw_key(w, "id");
	jsonw_string(w, r->id);
	jsonw_key(w, "outcome");
	jsonw_string(w, compat_row_word(r, buf, sizeof(buf)));
	jsonw_key(w, "memory_type");
	jsonw_string(w, compat_memtype_word(r->memtype));
	jsonw_key(w, "class");
	jsonw_string(w, compat_class_word(r->cls));
	jsonw_key(w, "detail");
	jsonw_string(w, r->detail);
	jsonw_object_end(w);
}

static void
write_bar(struct jsonw *w, const struct compat_bar *bar)
{

	jsonw_object_begin(w);
	jsonw_key(w, "device");
	report_write_sel(w, &bar->sel);
	jsonw_key(w, "reg");
	jsonw_u64(w, (uint64_t)bar->reg);
	jsonw_key(w, "length");
	jsonw_u64(w, bar->length);
	jsonw_key(w, "run");
	jsonw_bool(w, bar->run);
	jsonw_key(w, "why");
	jsonw_string(w, bar->why);
	jsonw_key(w, "rows");
	jsonw_array_begin(w);
	for (size_t i = 0; i < bar->nrows; i++)
		write_row(w, &bar->row[i]);
	jsonw_array_end(w);
	jsonw_object_end(w);
}

void
compat_report_json(FILE *out, const struct compat_result *r,
    const struct hostinfo *h)
{
	struct jsonw w;

	jsonw_init(&w, out);
	jsonw_object_begin(&w);
	report_write_head(&w, COMPAT_SCHEMA_NAME, COMPAT_SCHEMA_VERSION,
	    COMPAT_TOOL_NAME, COMPAT_TOOL_VERSION, h);
	jsonw_key(&w, "counter");
	jsonw_bool(&w, r->counter);
	jsonw_key(&w, "bars");
	jsonw_array_begin(&w);
	for (size_t i = 0; i < r->nbars; i++)
		write_bar(&w, &r->bar[i]);
	jsonw_array_end(&w);
	jsonw_object_end(&w);
	fputc('\n', out);
}

void
compat_report_text(FILE *out, const struct compat_result *r)
{
	char selstr[SEL_TEXT_MAX], buf[COMPAT_WORD_MAX];

	fprintf(out, "The accesses an application sees through the windows of "
	    "the BARs (%s the accesses served at EL0).\n\n", r->counter ?
	    "the kernel counts" : "the kernel does not count");
	for (size_t i = 0; i < r->nbars; i++) {
		const struct compat_bar *b = &r->bar[i];

		sel_fields_format(b->sel.pc_domain, b->sel.pc_bus,
		    b->sel.pc_dev, b->sel.pc_func, selstr, sizeof(selstr));
		fprintf(out, "pci%s reg %d:%s%s\n", selstr, b->reg,
		    b->run ? "" : " not run: ", b->run ? "" : b->why);
		for (size_t k = 0; k < b->nrows; k++)
			fprintf(out, "  %-40s %-12s %-7s %s\n", b->row[k].id,
			    compat_row_word(&b->row[k], buf, sizeof(buf)),
			    compat_memtype_word(b->row[k].memtype),
			    b->row[k].detail);
	}
}

/*
 * The document of a run and its exit status: success, or a failure with the
 * reason on the error stream when no BAR ran.
 */
int
compat_finish(const struct compat_result *r, const struct hostinfo *h,
    bool json, FILE *out, FILE *err)
{

	if (json)
		compat_report_json(out, r, h);
	else
		compat_report_text(out, r);
	if (compat_any_run(r))
		return (EXIT_SUCCESS);
	if (r->nbars == 0) {
		fprintf(err, "barcompat: no display device with a prefetchable "
		    "BAR of two windows was found (see pciebench --list)\n");
		return (EXIT_FAILURE);
	}
	/* One line per BAR that was found and did not run, then the remedy. */
	for (size_t i = 0; i < r->nbars; i++) {
		const struct compat_bar *b = &r->bar[i];
		char sel[SEL_TEXT_MAX];

		if (b->run && b->nrows > 0)
			continue;
		sel_fields_format(b->sel.pc_domain, b->sel.pc_bus,
		    b->sel.pc_dev, b->sel.pc_func, sel, sizeof(sel));
		fprintf(err, "barcompat: pci%s reg %d could not be run: %s\n",
		    sel, b->reg, b->run ? "no row was recorded" : b->why);
	}
	fprintf(err, "barcompat: no BAR was tested; fix the reason above or "
	    "select another display device (see pciebench --list)\n");
	return (EXIT_FAILURE);
}
