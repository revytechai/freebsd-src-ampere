/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The compatibility suite of the mappings of PCIe windows, as a test of the
 * kernel it runs on: it maps the last window of a prefetchable BAR of a display
 * device, as an application does, and checks what must hold on every kernel,
 * whatever the series: a store through a mapping that cannot write is refused,
 * the kernel does not write into one, and no mapping that a store went through is
 * of Normal memory.  Comparing the rows with another kernel is the job of
 * compare.py --compat, which needs two boots.
 *
 * It needs root, and skips when there is no BAR to map.  It stores only when
 * the configuration variable allow_write names the BAR (domain:bus:slot:
 * function:register, as pciebench --allow-write does), and only through a
 * mapping the kernel gave a Device attribute; without allow_write, or under a
 * Normal grant, the store rows are "not run", and the test still checks the
 * mapping and the loads, which hold on every kernel.
 */

#include <sys/types.h>

#include <atf-c.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "compat.h"
#include "shared/writepat.h"

/* The BAR of the run: found, and whether the test may store into it. */
struct found {
	struct compat_target	t;
	bool			ok;
};

static const struct compat_row *
row(const struct compat_bar *b, const char *id)
{

	for (size_t i = 0; i < b->nrows; i++)
		if (strcmp(b->row[i].id, id) == 0)
			return (&b->row[i]);
	return (NULL);
}

static bool
allowed(const char *allow, const struct pcisel *sel, int reg)
{
	struct write_target t;

	return (allow != NULL && write_target_parse(allow, &t) &&
	    t.reg == reg && sel_equal(&t.sel, sel));
}

/* The first display BAR that can be read and holds two windows. */
static struct found
find_bar(int fd, struct devlist *dl, const char *allow)
{
	struct found f = { .ok = false };
	char why[REASON_MAX];

	for (size_t d = 0; d < dl->n && !f.ok; d++) {
		const struct devinfo *di = &dl->dev[d];

		if (!di->display || !bar_readable(fd, &di->sel, why,
		    sizeof(why)))
			continue;
		for (size_t i = 0; i < di->nbar && !f.ok; i++) {
			const struct bar *bar = &di->bar[i];

			if (!bar->prefetchable || !bar->enabled ||
			    bar->length < 2 * COMPAT_SPAN)
				continue;
			f.t = (struct compat_target){ .sel = di->sel,
			    .reg = bar->reg, .length = bar->length,
			    .may_write = allowed(allow, &di->sel, bar->reg) &&
			    write_driver_ok(di->driver) };
			f.ok = true;
		}
	}
	return (f);
}

ATF_TC(window_mapping_rules);
ATF_TC_HEAD(window_mapping_rules, tc)
{

	atf_tc_set_md_var(tc, "descr", "What an application sees through the "
	    "last window of a prefetchable BAR obeys the rules of a mapping");
	atf_tc_set_md_var(tc, "require.user", "root");
}
ATF_TC_BODY(window_mapping_rules, tc)
{
	struct devlist dl = { 0 };
	struct compat_bar bar;
	struct found f;
	const char *allow = atf_tc_has_config_var(tc, "allow_write") ?
	    atf_tc_get_config_var(tc, "allow_write") : NULL;
	const struct compat_row *r;
	int fd;

	fd = open(PCI_DEVICE_NODE, O_RDWR);
	if (fd < 0)
		atf_tc_skip("cannot open %s", PCI_DEVICE_NODE);
	ATF_REQUIRE_EQ(0, devlist_read(fd, &dl));
	f = find_bar(fd, &dl, allow);
	if (!f.ok)
		atf_tc_skip("no readable prefetchable BAR of a display device "
		    "with two windows");
	memset(&bar, 0, sizeof(bar));
	compat_run_bar(fd, &f.t, &bar, compat_have_counter());
	ATF_REQUIRE(bar.run);
	/* The mapping is granted, and its aligned loads are served. */
	r = row(&bar, "map.ro.plain");
	ATF_REQUIRE(r != NULL);
	ATF_CHECK(r->outcome == COMPAT_OK);
	r = row(&bar, "load.aligned.ro");
	ATF_REQUIRE(r != NULL);
	ATF_CHECK(r->outcome == COMPAT_SERVED);
	/* The kernel never writes into a window that cannot be written. */
	r = row(&bar, "kernel.read_into_readonly");
	ATF_REQUIRE(r != NULL);
	ATF_CHECK(r->outcome == COMPAT_EFAULT || r->outcome == COMPAT_NOT_RUN);
	/* A store through a mapping that cannot write is refused. */
	r = row(&bar, "store.one.ro");
	ATF_REQUIRE(r != NULL);
	ATF_CHECK(r->outcome == COMPAT_SIGSEGV || r->outcome == COMPAT_NOT_RUN);
	r = row(&bar, "mprotect.remove.store");
	ATF_REQUIRE(r != NULL);
	ATF_CHECK(r->outcome == COMPAT_SIGSEGV || r->outcome == COMPAT_NOT_RUN);
	/* No mapping that a store went through is of Normal memory. */
	for (size_t i = 0; i < bar.nrows; i++) {
		const struct compat_row *w = &bar.row[i];

		if (strcmp(w->id, "store.aligned.rw") == 0 &&
		    w->outcome == COMPAT_OK) {
			r = row(&bar, "load.unaligned8.rw");
			ATF_REQUIRE(r != NULL);
			ATF_CHECK_MSG(r->memtype != COMPAT_MEMTYPE_NORMAL,
			    "a store went through a mapping of Normal memory");
		}
		if (strcmp(w->id, "mprotect.add.store") == 0 &&
		    w->outcome == COMPAT_OK) {
			r = row(&bar, "mprotect.add.rw_unaligned");
			ATF_REQUIRE(r != NULL);
			ATF_CHECK_MSG(r->memtype != COMPAT_MEMTYPE_NORMAL,
			    "a store went through a mapping of Normal memory "
			    "after mprotect() added write");
		}
	}
	devlist_free(&dl);
	close(fd);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, window_mapping_rules);
	return (atf_no_error());
}
