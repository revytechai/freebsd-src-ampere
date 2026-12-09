/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The memory attribute policy of the Device mappings of PCIe windows, and the
 * words and the decision of their knob: pure, so that they can be tested from
 * userland.  See pcie_device_mappings(4).
 */

#ifndef	_ARM64_PCIE_DEVICE_MAPPINGS_H_
#define	_ARM64_PCIE_DEVICE_MAPPINGS_H_

#include <sys/types.h>
#ifdef	_KERNEL
#include <sys/libkern.h>
#else
#include <stdlib.h>
#endif

/* A platform that needs the Device mappings registers with this. */
#include "pcie_platform.h"

/* The values of machdep.pcie_device_mappings.enable. */
enum arm64_pcie_enable {
	ARM64_PCIE_ENABLE_AUTO = 0,	/* on where the machine needs it */
	ARM64_PCIE_ENABLE_OFF,		/* never */
	ARM64_PCIE_ENABLE_ON		/* always */
};

/* The words of the knob, as the loader tunable is set and the sysctl reads. */
#define	ARM64_PCIE_ENABLE_WORD_AUTO	"auto"
#define	ARM64_PCIE_ENABLE_WORD_OFF	"off"
#define	ARM64_PCIE_ENABLE_WORD_ON	"on"

/* The values that the knob accepts, as machdep...enable_values lists them. */
#define	ARM64_PCIE_ENABLE_VALUES	\
	ARM64_PCIE_ENABLE_WORD_AUTO " " ARM64_PCIE_ENABLE_WORD_OFF " " \
	ARM64_PCIE_ENABLE_WORD_ON

/* The room for the word of the knob, with its end: more is not a word. */
#define	ARM64_PCIE_ENABLE_WORD_MAX	16

/* The name of the loader tunable of the knob. */
#define	ARM64_PCIE_ENABLE_TUNABLE	"machdep.pcie_device_mappings.enable"

/* The word of a value of the knob. */
static __inline const char *
arm64_pcie_enable_word(enum arm64_pcie_enable enable)
{

	switch (enable) {
	case ARM64_PCIE_ENABLE_AUTO:
		return (ARM64_PCIE_ENABLE_WORD_AUTO);
	case ARM64_PCIE_ENABLE_OFF:
		return (ARM64_PCIE_ENABLE_WORD_OFF);
	case ARM64_PCIE_ENABLE_ON:
		return (ARM64_PCIE_ENABLE_WORD_ON);
	}
	return (ARM64_PCIE_ENABLE_WORD_AUTO);
}

/*
 * The value of a word of the knob.  A word that is not on the list, or one
 * that is too long to be a word, is taken for auto, and "*known" says it was
 * not on the list; no word at all is auto, and is known.
 */
static __inline enum arm64_pcie_enable
arm64_pcie_enable_parse(const char *word, bool *known)
{
	static const enum arm64_pcie_enable all[] = { ARM64_PCIE_ENABLE_AUTO,
	    ARM64_PCIE_ENABLE_OFF, ARM64_PCIE_ENABLE_ON };
	size_t i, n;

	*known = true;
	if (word == NULL || word[0] == '\0')
		return (ARM64_PCIE_ENABLE_AUTO);
	for (n = 0; n < ARM64_PCIE_ENABLE_WORD_MAX && word[n] != '\0'; n++)
		;
	for (i = 0; i < nitems(all); i++)
		if (n < ARM64_PCIE_ENABLE_WORD_MAX &&
		    __builtin_strcmp(word, arm64_pcie_enable_word(all[i])) == 0)
			return (all[i]);
	*known = false;
	return (ARM64_PCIE_ENABLE_AUTO);
}

/* How a line of the console says to force the Device mappings on. */
#define	ARM64_PCIE_FORCE_ON_HINT	\
	ARM64_PCIE_ENABLE_TUNABLE "=\"" ARM64_PCIE_ENABLE_WORD_ON "\" in " \
	"/boot/loader.conf"

/*
 * The console line of a machine whose platforms could not tell whether it
 * needs the Device mappings: the argument is the reason, in words of the
 * platform that name no platform.
 */
#define	ARM64_PCIE_UNKNOWN_FMT	\
	"Device mappings of PCIe windows: cannot tell whether this machine " \
	"needs them: %s; they stay off, set " ARM64_PCIE_FORCE_ON_HINT \
	" to force them on; see " ARM64_PCIE_PLATFORM_DOC "\n"

/*
 * The console line of a word of the knob that is not on the list: the first
 * argument is the word, the second the list of the words.  It says what
 * becomes of the word and how to force the mappings on.
 */
#define	ARM64_PCIE_UNKNOWN_WORD_FMT	\
	ARM64_PCIE_ENABLE_TUNABLE "=\"%s\" is not one of \"%s\": it is " \
	"taken for " ARM64_PCIE_ENABLE_WORD_AUTO ", so the mappings are on " \
	"only where a platform claims the machine; to force them on set " \
	ARM64_PCIE_FORCE_ON_HINT "; see " ARM64_PCIE_PLATFORM_DOC "\n"

/*
 * The console line of an "off" that is refused: the first argument is the
 * platform that claims the machine.
 */
#define	ARM64_PCIE_REFUSED_FMT	\
	ARM64_PCIE_ENABLE_TUNABLE "=\"" ARM64_PCIE_ENABLE_WORD_OFF "\" is " \
	"refused: %s claims this machine and needs Device mappings, which " \
	"stay on; remove the setting or use \"" ARM64_PCIE_ENABLE_WORD_AUTO \
	"\"; see " ARM64_PCIE_PLATFORM_DOC "\n"

/* What the knob and the machine come to. */
struct arm64_pcie_resolved {
	bool	active;		/* the Device mappings are in effect */
	bool	refused;	/* "off" was asked for and is not allowed */
	bool	unknown;	/* the knob holds a word not on the list */
	enum arm64_pcie_enable	enable;	/* the value of the knob in effect */
};

/*
 * The lines of the console that the boot says, as a mask: the policy of what
 * is said is a pure function, so that a test runs every combination, and the
 * kernel only prints the lines that it names.
 */
enum arm64_pcie_say {
	ARM64_PCIE_SAY_NONE = 0,
	ARM64_PCIE_SAY_UNKNOWN_VALUE = 1 << 0,	/* knob not on the list */
	ARM64_PCIE_SAY_REFUSED = 1 << 1,	/* off asked, and refused */
	ARM64_PCIE_SAY_CANNOT_TELL = 1 << 2,	/* a platform could not tell */
	ARM64_PCIE_SAY_FORCED_ON = 1 << 3,	/* on by the knob alone */
	ARM64_PCIE_SAY_PLATFORM_ON = 1 << 4	/* on, a platform claims it */
};

/*
 * What the boot says: "cannot_tell" is whether a platform could not tell
 * whether the machine is its own, and "claimed" whether one claims it.  The
 * line that a platform could not tell says that the mappings stay off, so it
 * is said only where they do: never together with the line that they are on.
 */
static __inline u_int
arm64_pcie_say(const struct arm64_pcie_resolved *r, bool claimed,
    bool cannot_tell)
{
	u_int say = ARM64_PCIE_SAY_NONE;

	if (cannot_tell && !r->active)
		say |= ARM64_PCIE_SAY_CANNOT_TELL;
	if (r->unknown)
		say |= ARM64_PCIE_SAY_UNKNOWN_VALUE;
	if (r->refused)
		say |= ARM64_PCIE_SAY_REFUSED;
	if (r->active && !claimed)
		say |= ARM64_PCIE_SAY_FORCED_ON;
	if (r->active && claimed)
		say |= ARM64_PCIE_SAY_PLATFORM_ON;
	return (say);
}

/* Does [pa, pa + size) overlap [start, end)?  Overflow-safe. */
static __inline bool
arm64_pcie_overlap(uint64_t pa, uint64_t size, uint64_t start, uint64_t end)
{

	if (size == 0 || start >= end)
		return (false);
	return (pa < end && (pa >= start || size > start - pa));
}

/* The words of one range of the RAM map: its start, then its end. */
#define	ARM64_PCIE_RAM_RANGE_WORDS	2

/*
 * Does [pa, pa + size) overlap RAM?  "ram" is nram words, as physmem_all()
 * returns them: the start and the end of each range, so nram is twice the
 * number of ranges, and any number of ranges is looked at.
 */
static __inline bool
arm64_pcie_in_ram(uint64_t pa, uint64_t size, const uint64_t *ram, u_int nram)
{
	u_int i;

	for (i = 0; i + ARM64_PCIE_RAM_RANGE_WORDS <= nram;
	    i += ARM64_PCIE_RAM_RANGE_WORDS)
		if (arm64_pcie_overlap(pa, size, ram[i], ram[i + 1]))
			return (true);
	return (false);
}

/*
 * One range of the RAM map, as the decision holds it: [start, end).  The
 * kept map is sorted, its ranges are not empty and neither overlap nor
 * touch, so that a lookup is a binary search (arm64_pcie_ram_normalize()).
 */
struct arm64_pcie_ram_range {
	uint64_t	start;
	uint64_t	end;
};

/* Orders two ranges by their start; the comparison of qsort(). */
static __inline int
arm64_pcie_ram_cmp(const void *a, const void *b)
{
	const struct arm64_pcie_ram_range *x = a, *y = b;

	if (x->start != y->start)
		return (x->start < y->start ? -1 : 1);
	if (x->end != y->end)
		return (x->end < y->end ? -1 : 1);
	return (0);
}

/*
 * Make a RAM map searchable: drop the ranges with no room in them, sort the
 * rest by their start, and join those that overlap or touch.  Returns the
 * number of ranges that are left, which are the first ones of "r".  Whatever
 * order and overlap the firmware gave, an access overlaps the result exactly
 * where it overlaps one of the ranges that went in.  Done once, at boot.
 */
static __inline u_int
arm64_pcie_ram_normalize(struct arm64_pcie_ram_range *r, u_int n)
{
	u_int i, valid;

	for (i = valid = 0; i < n; i++)
		if (r[i].start < r[i].end)
			r[valid++] = r[i];
	if (valid > 1)
		qsort(r, valid, sizeof(r[0]), arm64_pcie_ram_cmp);
	for (i = n = 0; i < valid; i++) {
		if (n > 0 && r[i].start <= r[n - 1].end) {
			if (r[i].end > r[n - 1].end)
				r[n - 1].end = r[i].end;
		} else
			r[n++] = r[i];
	}
	return (n);
}

/*
 * Does [pa, pa + size) overlap RAM?  "r" is a map made by
 * arm64_pcie_ram_normalize(), n ranges.  The one range that can overlap is
 * the first that ends after pa: a binary search, O(log n), and the same
 * answer as arm64_pcie_in_ram() over the map that went in.
 */
static __inline bool
arm64_pcie_ram_overlaps(const struct arm64_pcie_ram_range *r, u_int n,
    uint64_t pa, uint64_t size)
{
	u_int low, high, mid;

	/* The first range with end > pa, or n when there is none. */
	for (low = 0, high = n; low < high; ) {
		mid = low + (high - low) / 2;
		if (r[mid].end > pa)
			high = mid;
		else
			low = mid + 1;
	}
	return (low < n && arm64_pcie_overlap(pa, size, r[low].start,
	    r[low].end));
}

/* The attributes that the policy tells apart, as the kernel names them. */
struct arm64_pcie_attrs {
	int	uncacheable;	/* VM_MEMATTR_UNCACHEABLE */
	int	write_combining;	/* VM_MEMATTR_WRITE_COMBINING */
	int	write_back;	/* VM_MEMATTR_WRITE_BACK */
	int	device;		/* VM_MEMATTR_DEVICE */
	int	device_bulk;	/* VM_MEMATTR_DEVICE_BULK */
	int	device_np;	/* VM_MEMATTR_DEVICE_NP */
};

/*
 * The attribute of a mapping of "attr", where the Device mappings are in
 * effect: one rule, for every path that makes a mapping.  A range that is RAM
 * is never changed.  Of a range that is not RAM, uncacheable (a register
 * mapping) becomes Device, write-combining (a window that the caller asked to
 * be gathered) becomes the bulk Device attribute, which the kernel emulates,
 * and Device stays.  Write-back, which no device window asks for, is also
 * Device when the mapping is a page of a window ("window_page": a /dev/mem
 * or device pager page), and stays write-back for a mapping of the kernel's,
 * which maps firmware tables with it.  Anything else stays as it was asked.
 */
static __inline int
arm64_pcie_memattr_policy(const struct arm64_pcie_attrs *a, int attr,
    bool in_ram, bool window_page)
{

	if (in_ram)
		return (attr);
	if (attr == a->uncacheable)
		return (a->device);
	if (attr == a->write_combining)
		return (a->device_bulk);
	if (attr == a->write_back && window_page)
		return (a->device);
	return (attr);
}

/*
 * Can the rule change "attr" at all?  Of a mapping that is not RAM it
 * changes uncacheable, write-combining, and write-back for a page of a
 * window; any other attribute stays as it was asked, so the caller need not
 * look at the RAM map or the kept ranges to decide it.
 */
static __inline bool
arm64_pcie_attr_may_change(const struct arm64_pcie_attrs *a, int attr,
    bool window_page)
{

	return (attr == a->uncacheable || attr == a->write_combining ||
	    (attr == a->write_back && window_page));
}

/*
 * Is "attr" one of the Device attributes?  A Realm guest maps a device as
 * non-secure shared, whatever the Device attribute it was given by the rule.
 */
static __inline bool
arm64_pcie_is_device(const struct arm64_pcie_attrs *a, int attr)
{

	return (attr == a->device || attr == a->device_bulk ||
	    attr == a->device_np);
}

/* What the knob and the detection of the machine come to. */
static __inline struct arm64_pcie_resolved
arm64_pcie_device_mappings_resolve(bool detected, enum arm64_pcie_enable enable,
    bool known)
{
	struct arm64_pcie_resolved r;

	r.active = detected || enable == ARM64_PCIE_ENABLE_ON;
	r.refused = detected && enable == ARM64_PCIE_ENABLE_OFF;
	r.unknown = !known;
	/* The value in effect: off that is refused leaves the mappings on. */
	r.enable = r.refused ? ARM64_PCIE_ENABLE_ON : enable;
	return (r);
}

#endif	/* _ARM64_PCIE_DEVICE_MAPPINGS_H_ */
