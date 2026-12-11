/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Stores into the window of a BAR, and only when the caller asked for them for
 * that BAR with --allow-write.  The one place in the tool that writes to a
 * device.  What it writes, and where: aligned eight- and sixteen-byte stores of
 * a pattern, into the last window of the BAR, which is the farthest from the
 * start of the memory where firmware keeps its frame buffer; and after each
 * pass a readback that counts the words that do not hold the pattern.  Before
 * any timing one page is written and read back; a window that does not hold
 * what was written is not a writable memory window, and nothing more is written
 * to that BAR.  A device that a driver other than the display stub owns is not
 * written to at all.  No libc memcpy or memset touches the mapping: their tails
 * are unaligned stores, which a Device mapping refuses.  A fault is a result
 * (its address is recorded), not the end of the run.
 */

#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/pciio.h>

#include <dev/pci/pcireg.h>

#include <sys/param.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pciebench.h"
#include "shared/writepat.h"

/* The bytes written and read back before anything is timed: one page. */
#define	WRITE_PROBE_BYTES	4096

/* What a guarded call does with the window. */
enum write_op {
	WRITE_OP_STORE,
	WRITE_OP_CHECK,
};

/*
 * The attributes a window is written through: first the Device attribute that
 * the test asks for itself (an uncached, non-gathering mapping, the one a store
 * may go through on any kernel), then the ones the reads ask for.  The others
 * are written only when the kernel gives them a Device attribute: on a kernel
 * where the series is not active they are Normal, and a store through a Normal
 * mapping of a window is the case of the erratum.
 */
#define	WRITE_TAG_DEVICE	"dev"
#define	WRITE_NOT_RUN		"not run: Normal-attribute stores are the " \
				"erratum case; this kernel gives the mapping a " \
				"Normal attribute"

static size_t
write_attr_count(void)
{

	return (bar_read_only_attr_count() + 1);
}

static const char *
write_attr_tag(size_t a)
{

	return (a == 0 ? WRITE_TAG_DEVICE : bar_attr_tag(a - 1));
}

static int
write_attr_value(size_t a)
{

	return (a == 0 ? BAR_MEMATTR_DEVICE : bar_attr_value(a - 1));
}

/* After one attribute: go on to the next, or write nothing more to the BAR. */
enum write_next {
	WRITE_NEXT_GO_ON,
	WRITE_NEXT_STOP,
};

struct write_job {
	enum write_op		op;
	enum write_width	width;
	volatile uint64_t	*p;
	uint64_t		words;
	uint64_t		seed;
	uint64_t		bad;	/* the result of a check */
};

struct write_ids {
	char	bw[WRITE_WIDTH_COUNT][MEASURE_ID_MAX];
	char	bad[MEASURE_ID_MAX];
	char	alias[MEASURE_ID_MAX];
};

/*
 * The seeds of the pattern of one mapping: the seeds of the test, each mixed with
 * a number that is new for every mapping, so that a window that holds the pattern
 * of an earlier mapping (or of an earlier run) is not taken for one that was
 * written now.
 */
struct write_seeds {
	uint64_t	seed[WRITE_WIDTH_COUNT];
};

static struct write_seeds
write_seeds_new(void)
{
	uint64_t nonce = now_ns();

	return ((struct write_seeds){ .seed = {
	    [WRITE_WIDTH_8] = WRITE_PATTERN_SEED_8 ^ nonce,
	    [WRITE_WIDTH_16] = WRITE_PATTERN_SEED_16 ^ nonce } });
}

static void
write_do(void *arg)
{
	struct write_job *j = arg;

	if (j->op == WRITE_OP_CHECK)
		j->bad = write_mismatches(j->p, j->words, j->seed);
	else if (j->width == WRITE_WIDTH_8)
		write_stores_8(j->p, j->words, j->seed);
	else
		write_stores_16((volatile __uint128_t *)(uintptr_t)j->p,
		    j->words / WRITE_WORDS_PER_16, j->seed);
}

static void
write_ids(struct write_ids *w, const char *selstr, int reg, const char *tag)
{
	static const char *const width[WRITE_WIDTH_COUNT] = {
		[WRITE_WIDTH_8] = "write_bw_8", [WRITE_WIDTH_16] = "write_bw_16",
	};

	for (int i = 0; i < WRITE_WIDTH_COUNT; i++)
		bar_measure_id(w->bw[i], sizeof(w->bw[i]), selstr, reg, tag,
		    width[i]);
	bar_measure_id(w->bad, sizeof(w->bad), selstr, reg, tag,
	    "write_readback_mismatches");
	bar_measure_id(w->alias, sizeof(w->alias), selstr, reg, tag,
	    "alias_readback_matches");
}

static void
write_mark(struct bench *b, const struct write_ids *w,
    enum unavailable_code code, const char *why)
{

	for (int i = 0; i < WRITE_WIDTH_COUNT; i++)
		bench_unavailable(b, w->bw[i], "BAR store bandwidth", code,
		    why);
	bench_unavailable(b, w->bad, "Words that did not read back", code,
	    why);
	bench_unavailable(b, w->alias, "Read-only mapping reads what was "
	    "written", code, why);
}

/* One guarded pass; false and the reason if it faulted. */
static bool
write_pass(struct write_job *j, char *why, size_t len)
{
	uintptr_t addr = 0;

	if (write_guarded(write_do, j, &addr))
		return (true);
	snprintf(why, len, "a store or a load faulted at address %#jx; "
	    "nothing more was written to this BAR", (uintmax_t)addr);
	return (false);
}

/*
 * The timed stores of both widths with the readback after each.  Nothing is
 * recorded until every pass has gone through, so that a fault half way leaves
 * no measure with a value and a fault at once.
 */
static bool
write_timed(struct bench *b, const struct write_ids *w, volatile uint64_t *p,
    uint64_t span, const struct write_seeds *seeds, char *why, size_t len)
{
	uint64_t words = span / WRITE_BYTES_8, bad = 0;
	uint64_t t0[WRITE_WIDTH_COUNT], t1[WRITE_WIDTH_COUNT];

	for (int i = 0; i < WRITE_WIDTH_COUNT; i++) {
		struct write_job j = { .op = WRITE_OP_STORE,
		    .width = (enum write_width)i, .p = p, .words = words,
		    .seed = seeds->seed[i] };

		t0[i] = now_ns();
		if (!write_pass(&j, why, len))
			return (false);
		t1[i] = now_ns();
		j.op = WRITE_OP_CHECK;
		if (!write_pass(&j, why, len))
			return (false);
		bad += j.bad;
	}
	for (int i = 0; i < WRITE_WIDTH_COUNT; i++)
		bench_add_rate(b, w->bw[i], "BAR store bandwidth", "MiB/s",
		    ROLE_PROBE, (double)span / UNIT_BYTES_PER_MIB, t0[i], t1[i]);
	bench_add(b, w->bad, "Words that did not read back", "count",
	    ROLE_PROBE, DIR_LOWER_IS_BETTER, (double)bad);
	return (true);
}

/*
 * The page that is written and read back before anything is timed: true when
 * the window holds it; false with the measures marked (faulted or not
 * writable), and the code and the reason left in *stop.
 */
static bool
write_probe(struct bench *b, const struct write_ids *w, volatile uint64_t *p,
    const struct write_seeds *seeds, struct bar_ref *stop)
{
	char why[REASON_MAX];
	struct write_job j = { .op = WRITE_OP_STORE, .width = WRITE_WIDTH_8,
	    .p = p, .words = WRITE_PROBE_BYTES / WRITE_BYTES_8,
	    .seed = seeds->seed[WRITE_WIDTH_8] };

	stop->code = UNAVAILABLE_FAULTED;
	if (write_pass(&j, why, sizeof(why))) {
		j.op = WRITE_OP_CHECK;
		if (write_pass(&j, why, sizeof(why))) {
			if (j.bad == 0)
				return (true);
			stop->code = UNAVAILABLE_NOT_WRITABLE;
			strlcpy(why, "the window does not hold what was "
			    "written; this BAR is not a writable memory window",
			    sizeof(why));
		}
	}
	write_mark(b, w, stop->code, why);
	strlcpy(stop->reason, why, sizeof(stop->reason));
	return (false);
}

/*
 * The window inside the mapping that the kernel gave: false when the BAR is
 * not the size that was listed, so that the offset would leave the mapping.
 */
static bool
write_window_fits(const struct pci_bar_mmap *pbm, const struct bar *bar,
    uint64_t span)
{
	uint64_t off = write_window_offset(bar->length, span);

	return (pbm->pbm_bar_length >= bar->length &&
	    pbm->pbm_bar_off + off + span <= pbm->pbm_map_length);
}

/*
 * One attribute: map the last window read-write, write a page and read it
 * back, then the timed stores.  The code and the reason of what ended the
 * writes to the BAR are left in *stop when it is not GO_ON.
 */
static enum write_next
write_attr(struct bench *b, int fd, const struct devinfo *di,
    const struct bar *bar, uint64_t span, size_t ai, const char *selstr,
    struct bar_ref *stop)
{
	struct pci_bar_mmap pbm;
	struct write_ids w;
	char why[REASON_MAX];
	volatile uint64_t *p;
	struct write_seeds seeds = write_seeds_new();
	enum write_next next = WRITE_NEXT_STOP;

	write_ids(&w, selstr, bar->reg, write_attr_tag(ai));
	if (bar_mmap(fd, &di->sel, bar->reg, PCIIO_BAR_MMAP_RW,
	    write_attr_value(ai), &pbm) != 0) {
		snprintf(why, sizeof(why), "PCIOCBARMMAP (read-write): %s; "
		    "nothing was written", strerror(errno));
		write_mark(b, &w, UNAVAILABLE_MAP_REFUSED, why);
		return (WRITE_NEXT_GO_ON);
	}
	if (!write_window_fits(&pbm, bar, span)) {
		snprintf(why, sizeof(why), "the mapping is %ju bytes and the "
		    "BAR was listed as %ju: it is not the BAR that was listed; "
		    "nothing was written", (uintmax_t)pbm.pbm_bar_length,
		    (uintmax_t)bar->length);
		write_mark(b, &w, UNAVAILABLE_MAP_REFUSED, why);
		munmap(pbm.pbm_map_base, pbm.pbm_map_length);
		return (WRITE_NEXT_GO_ON);
	}
	if (!bar_attr_is_device(pbm.pbm_memattr)) {
		/* Mapped, never stored through: nothing more is made of it. */
		write_mark(b, &w, UNAVAILABLE_NOT_WRITABLE, WRITE_NOT_RUN);
		munmap(pbm.pbm_map_base, pbm.pbm_map_length);
		return (WRITE_NEXT_GO_ON);
	}
	p = (volatile uint64_t *)(uintptr_t)((uintptr_t)pbm.pbm_map_base +
	    (uintptr_t)pbm.pbm_bar_off +
	    (uintptr_t)write_window_offset(bar->length, span));
	if (write_probe(b, &w, p, &seeds, stop)) {
		if (write_timed(b, &w, p, span, &seeds, why, sizeof(why))) {
			bar_alias_check(b, fd, di, bar, span, selstr,
			    write_attr_tag(ai), seeds.seed[WRITE_WIDTH_16]);
			next = WRITE_NEXT_GO_ON;
		} else {
			write_mark(b, &w, UNAVAILABLE_FAULTED, why);
			stop->code = UNAVAILABLE_FAULTED;
			strlcpy(stop->reason, why, sizeof(stop->reason));
		}
	}
	munmap(pbm.pbm_map_base, pbm.pbm_map_length);
	return (next);
}

/* The BAR that an earlier run found it must not write to again, or NULL. */
static const struct bar_ref *
write_stopped(const struct bench *b, const struct pcisel *sel, int reg)
{

	for (size_t i = 0; i < b->nstopped; i++)
		if (b->stopped[i].reg == reg &&
		    sel_equal(&b->stopped[i].sel, sel))
			return (&b->stopped[i]);
	return (NULL);
}

static void
write_stop(struct bench *b, const struct pcisel *sel, const struct bar_ref *r)
{

	if (b->nstopped < nitems(b->stopped)) {
		b->stopped[b->nstopped] = *r;
		b->stopped[b->nstopped].sel = *sel;
		b->nstopped++;
	}
}

/* The pages of the span of a write: the same span as the reads. */
static uint64_t
write_span(const struct options *o, const struct bar *bar)
{
	uint64_t span = (uint64_t)1 << (63 - __builtin_clzll(o->bar_span));

	if (bar->length < span)
		span = (uint64_t)1 << (63 - __builtin_clzll(bar->length));
	return (span);
}

/*
 * The copies of the C library follow the stores: made only into a BAR whose
 * stores went through, said again when none were made.
 */
static void
copies_after(struct bench *b, int fd, const struct devinfo *di,
    const struct bar *bar, uint64_t span, const char *selstr,
    const char *refusal)
{
	const struct bar_ref *old = write_stopped(b, &di->sel, bar->reg);
	char msg[REASON_MAX];

	if (refusal != NULL) {
		snprintf(msg, sizeof(msg), "nothing was written: %s", refusal);
		bar_copy_mark(b, selstr, bar->reg, UNAVAILABLE_NOT_WRITABLE,
		    msg);
	} else if (old != NULL) {
		bar_copy_mark(b, selstr, bar->reg, old->code, old->reason);
	} else {
		bar_copy_run(b, fd, di, bar, span, selstr);
	}
}

void
bar_write_run(struct bench *b, int fd, const struct options *o,
    const struct devinfo *di, const struct bar *bar, const char *refusal)
{
	char selstr[SEL_TEXT_MAX], why[REASON_MAX], msg[REASON_MAX];
	struct write_ids w;
	uint64_t span = write_span(o, bar);

	sel_format(&di->sel, selstr, sizeof(selstr));
	if (refusal == NULL && !write_driver_ok(di->driver)) {
		snprintf(why, sizeof(why), "the driver %s owns this device",
		    di->driver);
		refusal = why;
	}
	if (refusal == NULL && span < WRITE_PROBE_BYTES)
		refusal = "the BAR is smaller than one page";
	for (size_t a = 0; a < write_attr_count(); a++) {
		const struct bar_ref *old = write_stopped(b, &di->sel, bar->reg);
		struct bar_ref stop = { .reg = bar->reg };

		write_ids(&w, selstr, bar->reg, write_attr_tag(a));
		if (refusal != NULL) {
			snprintf(msg, sizeof(msg), "nothing was written: %s",
			    refusal);
			write_mark(b, &w, UNAVAILABLE_NOT_WRITABLE, msg);
		} else if (old != NULL) {
			/* What ended the writes to this BAR, said again. */
			write_mark(b, &w, old->code, old->reason);
		} else if (write_attr(b, fd, di, bar, span, a, selstr, &stop) ==
		    WRITE_NEXT_STOP) {
			write_stop(b, &di->sel, &stop);
		}
	}
	copies_after(b, fd, di, bar, span, selstr, refusal);
}

/* Is there, in the list, a display device with this prefetchable BAR? */
static bool
write_target_found(const struct bench *b, const struct options *o,
    const struct write_target *t)
{

	if (o->have_dev && !sel_equal(&o->dev, &t->sel))
		return (true);		/* left out by --device, not by mistake */
	for (size_t d = 0; d < b->devs.n; d++) {
		const struct devinfo *di = &b->devs.dev[d];

		if (!di->display || !sel_equal(&di->sel, &t->sel))
			continue;
		for (size_t i = 0; i < di->nbar; i++)
			if (di->bar[i].reg == t->reg && di->bar[i].prefetchable)
				return (true);
	}
	return (false);
}

void
bar_write_unmatched(struct bench *b, const struct options *o)
{
	char selstr[SEL_TEXT_MAX], id[MEASURE_ID_MAX];

	for (size_t i = 0; i < o->nallow; i++) {
		if (write_target_found(b, o, &o->allow[i]))
			continue;
		sel_format(&o->allow[i].sel, selstr, sizeof(selstr));
		snprintf(id, sizeof(id), "bar." SEL_PREFIX "%s.reg%d.write",
		    selstr, o->allow[i].reg);
		bench_unavailable(b, id, "BAR stores", UNAVAILABLE_NO_DEVICE,
		    "--allow-write names no prefetchable memory BAR of a display "
		    "device; nothing was written; run --list and copy the "
		    "selector and the register of the BAR from it");
	}
}
