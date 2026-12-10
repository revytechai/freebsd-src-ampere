/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The alias check of the write test: after a window was written through a
 * mapping that can write, the same window is mapped again, read-only, and must
 * hold what was written.  A kernel gives the two mappings different attributes
 * (the one that cannot write may be the architecture's non-cacheable Normal
 * one, the other is Device), and the two must still see one memory.  Nothing is
 * stored here: the mapping is read-only and read through const volatile.
 */

#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/pciio.h>

#include <sys/param.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "pciebench.h"
#include "shared/barrier.h"
#include "shared/writepat.h"

/* The values of the measure: the window read back as written, or it did not. */
#define	ALIAS_MATCH		1.0
#define	ALIAS_MISMATCH		0.0

struct alias_job {
	const volatile uint64_t	*p;
	uint64_t		words;
	uint64_t		seed;
	uint64_t		bad;
};

static void
alias_read(void *arg)
{
	struct alias_job *j = arg;

	j->bad = write_mismatches(j->p, j->words, j->seed);
}

void
bar_alias_check(struct bench *b, int fd, const struct devinfo *di,
    const struct bar *bar, uint64_t span, const char *selstr, const char *tag,
    uint64_t seed)
{
	struct pci_bar_mmap pbm;
	struct alias_job j;
	char id[MEASURE_ID_MAX], why[REASON_MAX];
	uintptr_t addr = 0;

	bar_measure_id(id, sizeof(id), selstr, bar->reg, tag,
	    "alias_readback_matches");
	if (bar_mmap(fd, &di->sel, bar->reg, bar_access_flags(
	    MAP_ACCESS_READ_ONLY), bar_attr_value(0), &pbm) != 0) {
		int e = errno;

		snprintf(why, sizeof(why), "PCIOCBARMMAP (read-only): %s; the "
		    "stores above stand, only the read back through a second "
		    "mapping is missing%s", strerror(e), bar_refusal_hint(e));
		bench_unavailable(b, id, "Read-only mapping reads what was "
		    "written", UNAVAILABLE_MAP_REFUSED, why);
		return;
	}
	if (!bar_map_holds_window(&pbm, bar, span)) {
		bench_unavailable(b, id, "Read-only mapping reads what was "
		    "written", UNAVAILABLE_MAP_REFUSED, "the read-only mapping "
		    "does not hold the last window of the BAR; the stores "
		    "above stand, only the read back is missing");
		munmap(pbm.pbm_map_base, pbm.pbm_map_length);
		return;
	}
	j = (struct alias_job){ .words = span / WRITE_BYTES_8, .seed = seed,
	    .p = (const volatile uint64_t *)(uintptr_t)((uintptr_t)
	    pbm.pbm_map_base + (uintptr_t)pbm.pbm_bar_off +
	    (uintptr_t)write_window_offset(bar->length, span)) };
	/* The stores went through another translation: order them first. */
	window_barrier();
	if (!write_guarded(alias_read, &j, &addr)) {
		snprintf(why, sizeof(why), "a load through the read-only "
		    "mapping faulted at address %#jx", (uintmax_t)addr);
		bench_unavailable(b, id, "Read-only mapping reads what was "
		    "written", UNAVAILABLE_FAULTED, why);
	} else {
		bench_add(b, id, "Read-only mapping reads what was written",
		    "flag", ROLE_CONTROL, DIR_HIGHER_IS_BETTER,
		    j.bad == 0 ? ALIAS_MATCH : ALIAS_MISMATCH);
	}
	munmap(pbm.pbm_map_base, pbm.pbm_map_length);
}
