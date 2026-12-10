/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Reads of the prefetchable memory BARs of the display devices through
 * PCIOCBARMMAP, with the mapping asked as write-combining and as
 * uncacheable.  Only reads: the mapping is read-only (the write flag of the
 * request is not set) and the loads are aligned eight-byte loads.
 */

#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/pciio.h>

#include <machine/vm.h>

#include <dev/pci/pcireg.h>

#include <sys/param.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "pciebench.h"
#include "shared/stream.h"

/*
 * The attributes that user mappings are asked for are the kernel's own
 * constants, from <machine/vm.h>; the kernel's write-combining is its
 * write-through on arm64.  The constant of the Device mapping of a bulk window
 * is not in every installed header, so it is given here as the kernel has it.
 */
#ifndef VM_MEMATTR_WRITE_COMBINING
#ifdef __aarch64__
#define	VM_MEMATTR_WRITE_COMBINING	VM_MEMATTR_WRITE_THROUGH
#else
#error "pciebench needs VM_MEMATTR_WRITE_COMBINING from <machine/vm.h>"
#endif
#endif

/* The generator of the random offsets (a 64-bit linear congruential one). */
#define	LCG_MULTIPLIER		6364136223846793005ULL
#define	LCG_INCREMENT		1442695040888963407ULL
#define	LCG_SEED		0x9e3779b97f4a7c15ULL
/* The bits of the generator that are used: the high ones are the better. */
#define	LCG_SHIFT		17
/* The depth of the capability walk, so that a loop in the list ends. */
#define	CAP_WALK_MAX		48
#define	CAP_PTR_MASK		0xfc

static const struct {
	const char	*tag;		/* in the id of the measure */
	const char	*asked;		/* as the tool and the mapping say it */
	int		value;
} attrs[] = {
	{ "wc", "write-combining",
	    VM_MEMATTR_WRITE_COMBINING },
	{ "uc", "uncacheable", VM_MEMATTR_UNCACHEABLE },
};

bool
bar_attr_is_device(int memattr)
{

	return (memattr == VM_MEMATTR_DEVICE_nGnRnE ||
	    memattr == VM_MEMATTR_DEVICE_nGnRE ||
	    memattr == VM_MEMATTR_DEVICE_BULK);
}

size_t
bar_attr_count(void)
{

	return (nitems(attrs));
}

const char *
bar_attr_tag(size_t attr)
{

	return (attrs[attr].tag);
}

int
bar_attr_value(size_t attr)
{

	return (attrs[attr].value);
}

const char *
memattr_name(int value)
{

#ifdef __aarch64__
	switch (value) {
	case VM_MEMATTR_DEVICE_nGnRnE:
		return ("device-nGnRnE");
	case VM_MEMATTR_UNCACHEABLE:
		return ("uncacheable");
	case VM_MEMATTR_WRITE_BACK:
		return ("write-back");
	case VM_MEMATTR_WRITE_THROUGH:
		return ("write-through (write-combining)");
	case VM_MEMATTR_DEVICE_nGnRE:
		return ("device-nGnRE");
	case VM_MEMATTR_TAGGED:
		return ("tagged");
	case VM_MEMATTR_DEVICE_BULK:
		return ("device-nGnRE-bulk");
	default:
		break;
	}
#else
	if (value == VM_MEMATTR_WRITE_COMBINING)
		return ("write-combining");
	if (value == VM_MEMATTR_UNCACHEABLE)
		return ("uncacheable");
#endif
	return ("unknown");
}

/* A configuration read of a device that is gone or powered off is all ones. */
#define	CFG_ALL_ONES_16		0xffff

/*
 * The power state of the device: true when the Power Management capability
 * says D0, or when the device has none (it is then always on); false when it
 * says anything else, or when the capability list cannot be read.
 */
static bool
power_is_d0(int fd, const struct pcisel *sel, char *why, size_t len)
{
	uint32_t status, ptr, id, next, pmcs;

	if (!pci_cfg_read(fd, sel, PCIR_STATUS, sizeof(uint16_t), &status)) {
		snprintf(why, len, "the status register cannot be read");
		return (false);
	}
	if ((status & PCIM_STATUS_CAPPRESENT) == 0)
		return (true);
	if (!pci_cfg_read(fd, sel, PCIR_CAP_PTR, sizeof(uint8_t), &ptr)) {
		snprintf(why, len, "the power state is not known");
		return (false);
	}
	for (int hop = 0; hop < CAP_WALK_MAX; hop++) {
		ptr &= CAP_PTR_MASK;
		if (ptr == 0)
			return (true);
		if (!pci_cfg_read(fd, sel, (int)ptr + PCICAP_ID,
		    sizeof(uint8_t), &id) || !pci_cfg_read(fd, sel,
		    (int)ptr + PCICAP_NEXTPTR, sizeof(uint8_t), &next)) {
			snprintf(why, len, "the power state is not known");
			return (false);
		}
		if (id != PCIY_PMG) {
			ptr = next;
			continue;
		}
		if (!pci_cfg_read(fd, sel, (int)ptr + PCIR_POWER_STATUS,
		    sizeof(uint16_t), &pmcs)) {
			snprintf(why, len, "the power state is not known");
			return (false);
		}
		if ((pmcs & PCIM_PSTAT_DMASK) != PCIM_PSTAT_D0) {
			snprintf(why, len, "the device is not in power state D0");
			return (false);
		}
		return (true);
	}
	snprintf(why, len, "the capability list does not end");
	return (false);
}

/*
 * Is a read of the BAR safe: the device answers (a read of all ones is a
 * device that is gone or off), memory decoding is on, and it is in D0 (a
 * device in a lower power state may not answer, and a read that is not
 * answered is an error on the bus).  Only configuration reads; any doubt is
 * a no.
 */
bool
bar_readable(int fd, const struct pcisel *sel, char *why, size_t len)
{
	uint32_t vendor, cmd;

	if (!pci_cfg_read(fd, sel, PCIR_VENDOR, sizeof(uint16_t), &vendor) ||
	    vendor == CFG_ALL_ONES_16) {
		snprintf(why, len, "the device does not answer");
		return (false);
	}
	if (!pci_cfg_read(fd, sel, PCIR_COMMAND, sizeof(uint16_t), &cmd) ||
	    cmd == CFG_ALL_ONES_16) {
		snprintf(why, len, "the command register cannot be read");
		return (false);
	}
	if ((cmd & PCIM_CMD_MEMEN) == 0) {
		snprintf(why, len, "memory decoding is off");
		return (false);
	}
	return (power_is_d0(fd, sel, why, len));
}

/*
 * Random loads, each address depending on the value of the load before, so
 * that the time of one load is its latency and not the rate of a pipeline.
 * words is a power of two.
 */
static uint64_t
random_read(const volatile uint64_t *p, size_t words, uint64_t loads)
{
	uint64_t x = LCG_SEED, v = 0, sum = 0;

	for (uint64_t i = 0; i < loads; i++) {
		x = x * LCG_MULTIPLIER + LCG_INCREMENT;
		v = p[((x >> LCG_SHIFT) ^ (v & 1)) & (words - 1)];
		sum += v;
	}
	return (sum);
}

/* The ids of the measures of one attribute of one BAR. */
struct bar_ids {
	char	pass[STREAM_PASSES][MEASURE_ID_MAX];
	char	rand[MEASURE_ID_MAX];
};

const char *
stream_pass_word(enum stream_pass pass)
{

	switch (pass) {
	case STREAM_PASS_FIRST:
		return ("first");
	case STREAM_PASS_SECOND:
		return ("second");
	default:
		return ("invalid");
	}
}

void
bar_measure_id(char *buf, size_t len, const char *selstr, int reg,
    const char *tag, const char *name)
{

	snprintf(buf, len, "bar." SEL_PREFIX "%s.reg%d.%s.%s", selstr, reg, tag,
	    name);
}

static void
ids(struct bar_ids *ids, const char *selstr, int reg, const char *tag)
{
	char name[MEASURE_ID_MAX];

	for (int pass = 0; pass < STREAM_PASSES; pass++) {
		snprintf(name, sizeof(name), "stream_bw_%s",
		    stream_pass_word((enum stream_pass)pass));
		bar_measure_id(ids->pass[pass], sizeof(ids->pass[pass]), selstr,
		    reg, tag, name);
	}
	bar_measure_id(ids->rand, sizeof(ids->rand), selstr, reg, tag,
	    "random_latency");
}

int
bar_mmap(int fd, const struct pcisel *sel, int reg, int flags, int memattr,
    struct pci_bar_mmap *pbm)
{

	memset(pbm, 0, sizeof(*pbm));
	pbm->pbm_sel = *sel;
	pbm->pbm_reg = reg;
	pbm->pbm_flags = flags;
	pbm->pbm_memattr = memattr;
	return (ioctl(fd, PCIOCBARMMAP, pbm));
}

static void
mark_all(struct bench *b, const struct bar_ids *i, enum unavailable_code code,
    const char *why)
{

	for (int pass = 0; pass < STREAM_PASSES; pass++)
		bench_unavailable(b, i->pass[pass],
		    "BAR streaming read bandwidth", code, why);
	bench_unavailable(b, i->rand, "BAR random read latency", code, why);
}

static void
record_mapping(struct bench *b, const struct pcisel *sel, int reg,
    const char *asked, int asked_value, int granted)
{
	struct mapping m;

	for (size_t i = 0; i < b->nmap; i++)
		if (sel_equal(&b->map[i].sel, sel) && b->map[i].reg == reg &&
		    b->map[i].asked_value == asked_value)
			return;
	memset(&m, 0, sizeof(m));
	m.sel = *sel;
	m.reg = reg;
	strlcpy(m.asked, asked, sizeof(m.asked));
	m.asked_value = asked_value;
	m.granted_value = granted;
	strlcpy(m.granted, memattr_name(granted), sizeof(m.granted));
	bench_add_mapping(b, &m);
}

/* The largest power of two not above x (x is not 0). */
static uint64_t
pow2_floor(uint64_t x)
{

	return (1ULL << (63 - __builtin_clzll(x)));
}

void
bar_measure_window(struct bench *b, const char *selstr, int reg,
    const char *tag, const volatile uint64_t *p, uint64_t span,
    uint64_t rand_loads, bool first_is_cold)
{
	struct bar_ids i;
	uint64_t t[STREAM_PASSES + 1], sink = 0, r0, r1;

	ids(&i, selstr, reg, tag);
	/*
	 * The same window twice and then the random loads, with nothing
	 * between them but the clock: the results are recorded after the last
	 * load, so that no bookkeeping can touch the window in between.
	 */
	t[STREAM_PASS_FIRST] = now_ns();
	for (int pass = 0; pass < STREAM_PASSES; pass++) {
		sink += stream_sum(p, span / STREAM_LOAD_BYTES);
		t[pass + 1] = now_ns();
	}
	r0 = now_ns();
	sink += random_read(p, span / STREAM_LOAD_BYTES, rand_loads);
	r1 = now_ns();
	for (int pass = 0; pass < STREAM_PASSES; pass++) {
		if (pass == STREAM_PASS_FIRST && !first_is_cold) {
			bench_unavailable(b, i.pass[pass],
			    "BAR streaming read bandwidth", UNAVAILABLE_NOT_COLD,
			    "this window was read by an earlier run or "
			    "attribute, so its first pass is not cold; use "
			    "fewer --runs or a smaller --bar-span");
			continue;
		}
		bench_add_rate(b, i.pass[pass], "BAR streaming read bandwidth",
		    "MiB/s", ROLE_PROBE, (double)span / UNIT_BYTES_PER_MIB,
		    t[pass], t[pass + 1]);
	}
	bench_add(b, i.rand, "BAR random read latency", "ns", ROLE_PROBE,
	    DIR_LOWER_IS_BETTER, (double)(r1 - r0) / (double)rand_loads);
	(void)sink;
}

static void
one_attr(struct bench *b, int fd, const struct options *o,
    const struct devinfo *di, const struct bar *bar, size_t ai)
{
	struct pci_bar_mmap pbm;
	struct bar_ids i;
	char selstr[SEL_TEXT_MAX];
	char why[REASON_MAX];
	uint64_t span, nwin;
	const volatile uint64_t *p;

	sel_format(&di->sel, selstr, sizeof(selstr));
	ids(&i, selstr, bar->reg, attrs[ai].tag);
	span = pow2_floor(o->bar_span);
	if (bar->length < span)
		span = pow2_floor(bar->length);
	if (span < STREAM_LOAD_BYTES * STREAM_UNROLL) {
		mark_all(b, &i, UNAVAILABLE_TOO_SMALL,
		    "the BAR is smaller than one unrolled load");
		return;
	}
	nwin = bar->length / span;
	if (nwin < nitems(attrs)) {
		char have[SIZE_TEXT_MAX];

		size_format(span, have, sizeof(have));
		snprintf(why, sizeof(why), "the BAR holds %ju window of %s "
		    "and there are %zu attributes, each of which needs a "
		    "window of its own; reduce --bar-span or read a larger "
		    "BAR", (uintmax_t)nwin, have, nitems(attrs));
		mark_all(b, &i, UNAVAILABLE_TOO_SMALL, why);
		return;
	}
	/* Read-only: no write flag. */
	if (bar_mmap(fd, &di->sel, bar->reg, 0, attrs[ai].value, &pbm) != 0) {
		snprintf(why, sizeof(why), "PCIOCBARMMAP: %s; the kernel "
		    "refused the mapping, see dmesg", strerror(errno));
		mark_all(b, &i, UNAVAILABLE_MAP_REFUSED, why);
		return;
	}
	record_mapping(b, &di->sel, bar->reg, attrs[ai].asked,
	    attrs[ai].value, pbm.pbm_memattr);
	/* Each attribute of each run takes the next window in turn. */
	p = (const volatile uint64_t *)(uintptr_t)((uintptr_t)pbm.pbm_map_base +
	    (uintptr_t)pbm.pbm_bar_off + (uintptr_t)(bar_window_index(
	    (uint64_t)b->run, ai, nitems(attrs), nwin) * span));
	bar_measure_window(b, selstr, bar->reg, attrs[ai].tag, p, span,
	    o->rand_loads, bar_window_fresh((uint64_t)b->run, ai,
	    nitems(attrs), nwin));
	munmap(pbm.pbm_map_base, pbm.pbm_map_length);
}

/* The reason a small BAR is left out: its size, the limit, the way round. */
static void
skip_reason(const struct bar *bar, const struct options *o, char *why,
    size_t len)
{
	char have[SIZE_TEXT_MAX], limit[SIZE_TEXT_MAX];

	size_format(bar->length, have, sizeof(have));
	size_format(o->min_bar, limit, sizeof(limit));
	snprintf(why, len, "the BAR is %s, under --min-bar-size %s; pass "
	    "--min-bar-size 0 to read it", have, limit);
}

/* The write test of a BAR, when --allow-write named it. */
static void
bar_write_if_allowed(struct bench *b, int fd, const struct options *o,
    const struct devinfo *di, const struct bar *bar, const char *refusal)
{

	if (write_target_allowed(o, &di->sel, bar->reg))
		bar_write_run(b, fd, o, di, bar, refusal);
}

void
bar_run(struct bench *b, int fd, const struct options *o)
{
	size_t found = 0;

	if (!o->do_bar) {
		bench_unavailable(b, "bar.skipped", "BAR reads",
		    UNAVAILABLE_SKIPPED, "switched off by an option");
		return;
	}
	for (size_t d = 0; d < b->devs.n; d++) {
		const struct devinfo *di = &b->devs.dev[d];
		char selstr[SEL_TEXT_MAX];
		char why[REASON_MAX];
		bool readable;

		if (!di->display || (o->have_dev && !sel_equal(&di->sel, &o->dev)))
			continue;
		sel_format(&di->sel, selstr, sizeof(selstr));
		readable = bar_readable(fd, &di->sel, why, sizeof(why));
		for (size_t i = 0; i < di->nbar; i++) {
			const struct bar *bar = &di->bar[i];

			if (!bar->prefetchable)
				continue;
			found++;
			if (bar_skipped(bar, o->min_bar)) {
				skip_reason(bar, o, why, sizeof(why));
				for (size_t a = 0; a < nitems(attrs); a++) {
					struct bar_ids bi;

					ids(&bi, selstr, bar->reg, attrs[a].tag);
					mark_all(b, &bi, UNAVAILABLE_SKIPPED,
					    why);
				}
				bar_write_if_allowed(b, fd, o, di, bar, why);
				continue;
			}
			for (size_t a = 0; a < nitems(attrs); a++) {
				struct bar_ids bi;

				if (readable) {
					one_attr(b, fd, o, di, bar, a);
					continue;
				}
				ids(&bi, selstr, bar->reg, attrs[a].tag);
				mark_all(b, &bi, UNAVAILABLE_NOT_READABLE, why);
			}
			bar_write_if_allowed(b, fd, o, di, bar,
			    readable ? NULL : why);
		}
	}
	bar_write_unmatched(b, o);
	if (found == 0)
		bench_unavailable(b, "bar.none", "BAR reads",
		    UNAVAILABLE_NO_DEVICE, o->have_dev ?
		    "that device is not a display device with a prefetchable "
		    "memory BAR; BAR reads cover display devices only, see "
		    "--list" :
		    "no display device with a prefetchable memory BAR; see "
		    "--list");
}
