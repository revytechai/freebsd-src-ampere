/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <sys/param.h>

#include <string.h>

#include "pciebench.h"
#include "stats.h"

/* The widest line the text report writes. */
#define	REPORT_WIDTH	78
/* The note under a BAR line is indented past the BAR line's own indent. */
#define	BAR_NOTE_INDENT	16

/* Words from text, wrapped to the report width, every line indented. */
static void
print_wrapped(FILE *out, int indent, const char *text)
{
	int col = 0;
	const char *p = text;

	while (*p != '\0') {
		size_t n = strcspn(p, " ");

		if (col == 0)
			col = fprintf(out, "%*s", indent, "");
		else if (col + 1 + (int)n > REPORT_WIDTH) {
			fprintf(out, "\n");
			col = fprintf(out, "%*s", indent, "");
		} else
			col += fprintf(out, " ");
		col += fprintf(out, "%.*s", (int)n, p);
		p += n;
		p += strspn(p, " ");
	}
	if (col != 0)
		fprintf(out, "\n");
}

static void
print_measure(FILE *out, const struct measure *m)
{
	struct stats s;
	char line[REPORT_WIDTH + MEASURE_ID_MAX];

	print_wrapped(out, 2, m->title);
	if (m->nvalues == 0) {
		snprintf(line, sizeof(line), "%s: not available (%s)", m->id,
		    unavailable_word(m->unavailable));
		print_wrapped(out, 6, line);
		print_wrapped(out, 8, m->reason);
		return;
	}
	stats_summarize(m->values, m->nvalues, &s);
	snprintf(line, sizeof(line), "%s%s", m->id,
	    m->role == ROLE_CONTROL ? "  (control)" : "");
	print_wrapped(out, 6, line);
	snprintf(line, sizeof(line),
	    "median %.2f %s (%s), spread %.2f (min %.2f, max %.2f)",
	    s.median, m->unit, m->direction == DIR_HIGHER_IS_BETTER ?
	    "higher is better" : "lower is better", s.spread, s.min, s.max);
	print_wrapped(out, 6, line);
	if (m->nfailed > 0) {
		snprintf(line, sizeof(line), "failed in %zu run%s, the last "
		    "time: %s", m->nfailed, m->nfailed == 1 ? "" : "s",
		    m->reason);
		print_wrapped(out, 6, line);
	}
}

/* A size as people read it: KiB, MiB or GiB, whole when it is. */
void
size_format(uint64_t bytes, char *buf, size_t len)
{
	static const char *const units[] = { "bytes", "KiB", "MiB", "GiB",
	    "TiB" };
	size_t u = 0;

	while (bytes >= 1024 && bytes % 1024 == 0 && u < nitems(units) - 1) {
		bytes /= 1024;
		u++;
	}
	snprintf(buf, len, "%ju %s", (uintmax_t)bytes, units[u]);
}

void
report_text(FILE *out, const struct bench *b, const struct options *o,
    const struct hostinfo *h)
{
	char selstr[SEL_TEXT_MAX];

	fprintf(out, "pciebench %s, schema %s, on %s (%s), kernel %s\n",
	    PCIEBENCH_VERSION, PCIEBENCH_SCHEMA_VERSION, h->hostname,
	    h->machine, h->kern_ident);
	fprintf(out, "started %s, %d run%s, %d CPU%s\n", h->started, o->runs,
	    o->runs == 1 ? "" : "s", h->ncpu, h->ncpu == 1 ? "" : "s");
	fprintf(out, "\nMeasures: the median of the runs, then the spread, "
	    "the range of the runs.\n"
	    "A control (RAM copy, fork and exec) must not move between "
	    "kernels.\n");
	for (size_t i = 0; i < b->nm; i++)
		print_measure(out, &b->m[i]);
	if (b->dropped > 0) {
		char line[REPORT_WIDTH * 2];

		snprintf(line, sizeof(line), "%zu value%s could not be kept "
		    "(out of memory, or more than %d runs): the medians are "
		    "over fewer runs.", b->dropped, b->dropped == 1 ? "" : "s",
		    RUNS_MAX);
		fprintf(out, "\n");
		print_wrapped(out, 2, line);
	}
	fprintf(out, "\nMappings of the BARs (asked, then what the kernel "
	    "gave):\n");
	if (b->nmap == 0)
		fprintf(out, "  none\n");
	for (size_t i = 0; i < b->nmap; i++) {
		sel_format(&b->map[i].sel, selstr, sizeof(selstr));
		fprintf(out, "  pci%s reg %d: asked %s, access %s,\n"
		    "      got %s\n", selstr, b->map[i].reg, b->map[i].asked,
		    map_access_word(b->map[i].access), b->map[i].granted);
	}
	fprintf(out, "\nSysctls of the Device mappings of PCIe windows, "
	    "after each run:\n");
	for (size_t i = 0; i < b->nsc; i++) {
		const struct sysctl_obs *s = &b->sc[i];

		fprintf(out, "  %s:", s->name);
		if (!s->available)
			fprintf(out, " not present");
		for (size_t r = 0; r < s->nvalues; r++) {
			if (s->kind == SYSCTL_KIND_STRING)
				fprintf(out, " %s", s->text[r]);
			else if (s->kind == SYSCTL_KIND_BOOL)
				fprintf(out, " %s", s->num[r] ? "true" : "false");
			else
				fprintf(out, " %ju", (uintmax_t)s->num[r]);
		}
		fprintf(out, "\n");
	}
}

void
list_text(FILE *out, const struct devlist *dl, const struct options *o)
{
	char selstr[SEL_TEXT_MAX], name[SEL_TEXT_MAX + 8], size[SIZE_TEXT_MAX];

	fprintf(out, "%-16s %-8s %-8s %-8s %-8s %s\n", "device", "vendor", "id",
	    "class", "subclass", "memory BARs");
	for (size_t i = 0; i < dl->n; i++) {
		const struct devinfo *d = &dl->dev[i];

		sel_format(&d->sel, selstr, sizeof(selstr));
		snprintf(name, sizeof(name), SEL_PREFIX "%s", selstr);
		fprintf(out, "%-16s 0x%04x   0x%04x   0x%02x     0x%02x     %s\n",
		    name, d->vendor, d->device, d->class, d->subclass,
		    d->display && d->nbar == 0 ? "no memory BAR" :
		    d->display ? "" : "-");
		/* "reg16" is the configuration offset, in decimal, as the ids say. */
		for (size_t k = 0; k < d->nbar; k++) {
			size_format(d->bar[k].length, size, sizeof(size));
			fprintf(out, "%*sreg%d: %s, %s%s\n", 8, "",
			    d->bar[k].reg, d->bar[k].prefetchable ?
			    "prefetchable" : "plain", size,
			    d->bar[k].enabled ? "" : ", decoding off");
			if (bar_skipped(&d->bar[k], o->min_bar)) {
				size_format(o->min_bar, size, sizeof(size));
				fprintf(out, "%*sskipped: under --min-bar-size "
				    "%s\n", BAR_NOTE_INDENT, "", size);
			}
		}
	}
}
