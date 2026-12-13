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
#include <vm/vm.h>
#else
#include <stdlib.h>
#endif

/* A platform that needs the Device mappings registers with this. */
#include <dev/pci/pcie_attr_rule.h>
#include <dev/pci/pcie_knob_word.h>
#include <dev/pci/pcie_ecam_knob.h>
#include <dev/pci/pcie_platform.h>
#include <dev/pci/pcie_ram_map.h>
#include <dev/pci/pcie_window_protect.h>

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
 * the platform and how many platforms claim it.  Where the architecture has
 * the bulk Device attribute, which is not the Device one, the kernel emulates
 * the unaligned accesses that it faults on, and the line says so; where it has
 * not, there is nothing to emulate and the line does not claim it.
 */
#define	PCIE_PLATFORM_ON_FMT	\
	"%s: PCIe windows are Device mappings, kernel alignment faults on " \
	"write-combining windows are emulated (%u platform(s) claim this " \
	"machine)\n"
#define	PCIE_PLATFORM_ON_NO_EMULATION_FMT	\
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

/* The console line of a platform's claim, as the architecture's table has it. */
static __inline const char *
pcie_platform_on_fmt(const struct pcie_attrs *a)
{

	return (a->device_bulk != a->device ? PCIE_PLATFORM_ON_FMT :
	    PCIE_PLATFORM_ON_NO_EMULATION_FMT);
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
/* The same for a page of a window that a pager or a program maps. */
vm_memattr_t pcie_page_memattr(vm_paddr_t pa, vm_memattr_t attr);
/*
 * The same for the pages of a mapping that "read_view_ok" says may not be
 * given the read view of a window (pcie_window_read_view_allowed()): what
 * was asked as write-combining is a register window.
 */
vm_memattr_t pcie_page_memattr_view(vm_paddr_t pa, vm_memattr_t attr,
	    bool read_view_ok);
/*
 * The attribute of the page table entry of a mapping of a page of a window
 * whose own attribute is "attr", for the access of the mapping: what every
 * pmap asks when it makes an entry, for a page that is not memory.
 */
vm_memattr_t pcie_mapping_memattr(vm_memattr_t attr,
	    enum pcie_mapping_access access);
/*
 * The same for a mapping that can write: a page that a pager gave the read
 * attribute as its own (an uncached register mapping, on arm64) has a Device
 * entry, never the read view.  The arm64 pmap asks it for a page of a window;
 * where the read attribute is the bulk one, nothing changes and no pmap asks.
 */
vm_memattr_t pcie_write_mapping_memattr(vm_paddr_t pa, vm_memattr_t attr);
/*
 * May an entry of the page table with "attr" for the page at "pa", and that
 * "writable" says can write, exist?  Not where the entry is the read view of
 * a window: the pmaps assert it at every entry they make.
 */
bool	pcie_entry_allowed(vm_memattr_t attr, vm_paddr_t pa, bool writable);
/* Is the page at "pa" a window: not RAM, and not kept by a driver? */
bool	pcie_page_is_window(vm_paddr_t pa);
/*
 * Is "attr" one that a mapping of a window asked as write-combining has?
 */
bool	pcie_window_attr(int attr);
/*
 * Give the kernel mapping of [va, va + size), which maps a window and nothing
 * else, the permission of "prot" and the attribute that goes with it, in one
 * pass: no entry is writable with the read attribute, even while the change
 * is made.  "va" and "size" must be multiples of PAGE_SIZE.  EINVAL for pages
 * that are not physically contiguous, for a page that is not mapped, and for a
 * page of RAM or a range that a driver keeps.  The caller must own the mapping
 * of the whole range: two windows that are physically adjacent are not told
 * apart.  On arm64 the kernel checks the range again under the pmap lock
 * before it changes any of it: a page that is not a window, an entry that is
 * not the attribute of a window asked as write-combining, or pages that are
 * not physically contiguous make pcie_window_protect() return EINVAL and
 * change no mapping; it does not restore an earlier mapping.
 */
int	pcie_window_protect(void *va, vm_size_t size, vm_prot_t prot);
/*
 * Change the attribute of a range of the kernel's by "change", one run of
 * pages at a time, each run with the attribute that the rule gives it: a
 * range that is partly RAM and partly a window is changed in parts.
 * "kextract" gives the physical address of a page, 0 where it is not mapped.
 */
int	pcie_change_attr(uint64_t (*kextract)(uint64_t va),
	    int (*change)(uint64_t va, uint64_t size, int attr),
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
/* Does a platform claim this machine?  After pcie_device_mappings_init(). */
bool	pcie_machine_claimed(void);
/* Decide it all, once, before the first mapping of a window is made. */
void	pcie_device_mappings_init(void);
/*
 * How a host bridge reads its configuration: "platforms" is what the
 * registered platforms say of it, and the knob of hw.pci.device_mappings may
 * make it the aligned dword read, which is the stricter; never the other way.
 * The same answer for every architecture; after pcie_device_mappings_init().
 */
enum pcie_ecam_mode pcie_ecam_read_mode(enum pcie_ecam_mode platforms);
/*
 * Publish the properties of one host bridge as sysctls of its device, and say
 * them on a verbose boot: "r" is what the platforms say of it, "ecam_read" the
 * way its configuration reads are made, which is the bridge's own to know,
 * and "w" its windows, which tell how they are mapped: as asked where they
 * are kept, and by the rule of the machine where they are not.  Called after
 * the windows were kept or refused.
 */
struct pcie_bridge_windows;
void	pcie_bridge_sysctls(struct _device *dev, const struct pcie_bridge_id *id,
	    const struct pcie_bridge_resolved *r, enum pcie_ecam_mode ecam_read,
	    const struct pcie_bridge_windows *w);

/*
 * Provided by each architecture, in sys/<arch>/<arch>/
 * pcie_device_mappings_machdep.c.  An architecture that has none gets the
 * defaults of the framework, which match nothing and give no RAM, and its
 * mappings are never changed.
 */
/* The architecture's values for the attributes the rule tells apart. */
void	pcie_machdep_attrs(struct pcie_attrs *a);
/*
 * Change the permission and the attribute of a kernel mapping in one locked
 * pass; where the architecture has one attribute for both permissions, only
 * the permission changes.  0 or an errno.
 */
int	pcie_machdep_change_prot_attr(void *va, vm_size_t size, vm_prot_t prot,
	    int attr);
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
extern char pcie_ecam_knob_shown[PCIE_ECAM_KNOB_WORD_MAX];
#endif	/* _KERNEL */

#endif	/* _DEV_PCI_PCIE_DEVICE_MAPPINGS_H_ */
