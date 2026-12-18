/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The memory attribute policy of the Device mappings of PCIe windows, and the
 * words and the decision of their knob: pure, so that they can be tested from
 * userland.  The same for every architecture; what differs is the names the
 * architecture has for the attributes the policy tells apart and its RAM map,
 * which its provider gives (see the end of this file).  See
 * pcie_device_mappings(4).
 */

#ifndef	_DEV_PCI_PCIE_DEVICE_MAPPINGS_H_
#define	_DEV_PCI_PCIE_DEVICE_MAPPINGS_H_

#include <sys/types.h>
#ifdef	_KERNEL
#include <sys/libkern.h>
#else
#include <stdlib.h>
#endif

/* A platform that needs the Device mappings registers with this. */
#include <dev/pci/pcie_attr_rule.h>
#include <dev/pci/pcie_knob_word.h>
#include <dev/pci/pcie_platform.h>
#include <dev/pci/pcie_ram_map.h>

/* The values of hw.pci.device_mappings.enable. */
enum pcie_enable {
	PCIE_ENABLE_AUTO = 0,	/* on where the machine needs it */
	PCIE_ENABLE_OFF,		/* never */
	PCIE_ENABLE_ON		/* always */
};

/* The words of the knob, as the loader tunable is set and the sysctl reads. */
#define	PCIE_ENABLE_WORD_AUTO	"auto"
#define	PCIE_ENABLE_WORD_OFF	"off"
#define	PCIE_ENABLE_WORD_ON	"on"

/* The values that the knob accepts, as hw.pci.device_mappings.enable_values lists them. */
#define	PCIE_ENABLE_VALUES	\
	PCIE_ENABLE_WORD_AUTO " " PCIE_ENABLE_WORD_OFF " " \
	PCIE_ENABLE_WORD_ON

/* The room for the word of the knob, with its end: more is not a word. */
#define	PCIE_ENABLE_WORD_MAX	16

/* The name of the loader tunable of the knob. */
#define	PCIE_ENABLE_TUNABLE	"hw.pci.device_mappings.enable"

/* The word of a value of the knob, and the value of a word of it, exactly. */
PCIE_KNOB_FUNCS(pcie_enable, enum pcie_enable, PCIE_ENABLE_WORD_MAX,
    PCIE_ENABLE_WORD_AUTO, PCIE_ENABLE_WORD_OFF, PCIE_ENABLE_WORD_ON)

/* How a line of the console says to force the Device mappings on. */
#define	PCIE_FORCE_ON_HINT	\
	PCIE_ENABLE_TUNABLE "=\"" PCIE_ENABLE_WORD_ON "\" in " \
	"/boot/loader.conf"

/*
 * The console line of a machine whose platforms could not tell whether it
 * needs the Device mappings: the argument is the reason, in words of the
 * platform that name no platform.
 */
#define	PCIE_UNKNOWN_FMT	\
	"Device mappings of PCIe windows: cannot tell whether this machine " \
	"needs them: %s; they stay off, set " PCIE_FORCE_ON_HINT \
	" to force them on; see " PCIE_PLATFORM_DOC "\n"

/*
 * The console line of a word of the knob that is not on the list: the first
 * argument is the word, the second the list of the words.  It says what
 * becomes of the word and how to force the mappings on.
 */
#define	PCIE_UNKNOWN_WORD_FMT	\
	PCIE_ENABLE_TUNABLE "=\"%s\" is not one of \"%s\": it is " \
	"taken for " PCIE_ENABLE_WORD_AUTO ", so the mappings are on " \
	"only where a platform claims the machine; to force them on set " \
	PCIE_FORCE_ON_HINT "; see " PCIE_PLATFORM_DOC "\n"

/*
 * The console line of an "off" that is refused: the first argument is the
 * platform that claims the machine.
 */
#define	PCIE_REFUSED_FMT	\
	PCIE_ENABLE_TUNABLE "=\"" PCIE_ENABLE_WORD_OFF "\" is " \
	"refused: %s claims this machine and needs Device mappings, which " \
	"stay on; remove the setting or use \"" PCIE_ENABLE_WORD_AUTO \
	"\"; see " PCIE_PLATFORM_DOC "\n"

/*
 * The console line of a platform that claims the machine: the arguments are
 * the platform and how many platforms claim it.
 */
#define	PCIE_PLATFORM_ON_FMT	\
	"%s: PCIe windows are Device mappings (%u platform(s) claim this " \
	"machine)\n"

/* What the knob and the machine come to. */
struct pcie_resolved {
	bool	active;		/* the Device mappings are in effect */
	bool	refused;	/* "off" was asked for and is not allowed */
	bool	unknown;	/* the knob holds a word not on the list */
	enum pcie_enable	enable;	/* the value of the knob in effect */
};

/*
 * The lines of the console that the boot says, as a mask: the policy of what
 * is said is a pure function, so that a test runs every combination, and the
 * kernel only prints the lines that it names.
 */
enum pcie_say {
	PCIE_SAY_NONE = 0,
	PCIE_SAY_UNKNOWN_VALUE = 1 << 0,	/* knob not on the list */
	PCIE_SAY_REFUSED = 1 << 1,	/* off asked, and refused */
	PCIE_SAY_CANNOT_TELL = 1 << 2,	/* a platform could not tell */
	PCIE_SAY_FORCED_ON = 1 << 3,	/* on by the knob alone */
	PCIE_SAY_PLATFORM_ON = 1 << 4	/* on, a platform claims it */
};

/*
 * What the boot says: "cannot_tell" is whether a platform could not tell
 * whether the machine is its own, and "claimed" whether one claims it.  The
 * line that a platform could not tell says that the mappings stay off, so it
 * is said only where they do: never together with the line that they are on.
 */
static __inline u_int
pcie_say(const struct pcie_resolved *r, bool claimed,
    bool cannot_tell)
{
	u_int say = PCIE_SAY_NONE;

	if (cannot_tell && !r->active)
		say |= PCIE_SAY_CANNOT_TELL;
	if (r->unknown)
		say |= PCIE_SAY_UNKNOWN_VALUE;
	if (r->refused)
		say |= PCIE_SAY_REFUSED;
	if (r->active && !claimed)
		say |= PCIE_SAY_FORCED_ON;
	if (r->active && claimed)
		say |= PCIE_SAY_PLATFORM_ON;
	return (say);
}

/* What the knob and the detection of the machine come to. */
static __inline struct pcie_resolved
pcie_device_mappings_resolve(bool detected, enum pcie_enable enable,
    bool known)
{
	struct pcie_resolved r;

	r.active = detected || enable == PCIE_ENABLE_ON;
	r.refused = detected && enable == PCIE_ENABLE_OFF;
	r.unknown = !known;
	/* The value in effect: off that is refused leaves the mappings on. */
	r.enable = r.refused ? PCIE_ENABLE_ON : enable;
	return (r);
}

/*
 * The mappings are never in effect on a machine whose RAM map is empty: with
 * no RAM to leave alone, the rule would take the kernel's own memory for a
 * window and change its attribute.  The boot asks this after it takes the map.
 */
static __inline bool
pcie_device_mappings_usable(bool active, u_int nram)
{

	return (active && nram != 0);
}

#ifdef	_KERNEL
struct _device;

/*
 * What every architecture's pmap and the PCI drivers call.  Each is the
 * identity, after one load and one branch, where the mappings are off.
 */
/* Are the Device mappings of PCIe windows in effect? */
int	pcie_device_mappings_active(void);
/* The attribute of a mapping of the kernel's of a range, asked with "attr". */
vm_memattr_t pcie_memattr(vm_paddr_t pa, vm_size_t size, vm_memattr_t attr);
/* Use the mapping's maximum permission when the pager guarantees it. */
vm_memattr_t pcie_page_memattr(vm_paddr_t pa, vm_memattr_t attr,
	    enum pcie_mapping_access access);
/*
 * Change the attribute of a range of the kernel's by "change", one run of
 * pages at a time, each run with the attribute that the rule gives it: a
 * range that is partly RAM and partly a window is changed in parts.  The
 * whole of it, the look at each page and every run, is made with the
 * architecture's lock held ("lock" and "unlock" take and release the pmap
 * lock), as the stock change is one locked change; "kextract" and "change"
 * are called with it held and do not take it.  "kextract" gives the physical
 * address of a mapped page and returns false on a hole.  Prepare all runs
 * and their aliases before applying any attribute changes.
 */
int	pcie_change_attr(void (*lock)(void), void (*unlock)(void),
	    bool (*kextract)(uint64_t va, uint64_t *pa),
	    int (*change)(uint64_t va, uint64_t size, int attr, bool prepare),
	    uint64_t va, uint64_t size, int attr);
/*
 * Keep [pa, pa + size), a range that is not RAM and that a driver owns, as the
 * driver asks for it: the rule leaves it alone, as it leaves RAM.  The range
 * is whole pages.  Returns 0, EINVAL (an empty range, one that ends at the
 * end of the address space or wraps, or one that does not start and end on a
 * page boundary) or ENOSPC (the room for ranges is used up).  Every call is
 * an entry of its own; not before SI_SUB_LOCK; see pcie_device_mappings(4).
 */
int	pcie_keep_range(vm_paddr_t pa, vm_size_t size);
/* Release one entry with exactly these bounds: 0, EINVAL or ENOENT. */
int	pcie_release_range(vm_paddr_t pa, vm_size_t size);
/* Decide it all, once, before the first mapping of a window is made. */
void	pcie_device_mappings_init(void);

/*
 * Provided by each architecture, in sys/<arch>/<arch>/
 * pcie_device_mappings_machdep.c.  An architecture that has none gets the
 * defaults of the framework, which match nothing and give no RAM, and its
 * mappings are never changed.
 */
/* The architecture's values for the attributes the rule tells apart. */
void	pcie_machdep_attrs(struct pcie_attrs *a);
/*
 * The whole RAM of the machine, as the start and the end of each range, at
 * most "max" words; returns the number of words.  The whole RAM, not what is
 * left to the allocator: the kernel's own pages are RAM.
 */
u_int	pcie_machdep_ram_map(uint64_t *words, u_int max);

/*
 * The state that the sysctls of the framework show (hw.pci.device_mappings);
 * they are read-only, and written by the boot alone.
 */
extern bool pcie_device_mappings_state;
extern char pcie_device_mappings_enable[PCIE_ENABLE_WORD_MAX];
extern u_int pcie_kept_count_shown;
#endif	/* _KERNEL */

#endif	/* _DEV_PCI_PCIE_DEVICE_MAPPINGS_H_ */
