/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The Device mappings of PCIe windows and their knob: the state, the rule
 * applied to a mapping, the ranges that drivers keep, and the boot's decision.
 * The same for every architecture; what an architecture gives is the names of
 * its attributes and its RAM map (pcie_machdep_attrs(), pcie_machdep_ram_map()).
 * The sysctls are pcie_device_mappings_sysctl.c's.  See pcie_device_mappings(4).
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/kdb.h>
#include <sys/lock.h>
#include <sys/mutex.h>

#include <vm/vm.h>
#include <vm/vm_param.h>

#include <dev/pci/pcie_change_attr.h>
#include <dev/pci/pcie_device_mappings.h>
#include <dev/pci/pcie_kept_ranges.h>

/* What the sysctls show: the knob in effect, whether the mappings are on. */
char pcie_device_mappings_enable[PCIE_ENABLE_WORD_MAX];
bool pcie_device_mappings_state;
u_int pcie_kept_count_shown;

/*
 * The RAM map, taken before any driver can map a BAR, and made searchable:
 * sorted, with no empty range and none that overlaps another (see
 * pcie_ram_normalize()), so that a mapping asks it with a binary search.  It
 * is taken as the architecture gives it: nram words, the start and the end of
 * each range (twice the number of ranges).  The room is the one that the
 * kernel keeps for its own list of physical segments, which an architecture's
 * map does not outgrow (an architecture that would panics, or gives fewer).
 */
#define	PCIE_RAM_WORDS_MAX	PHYS_AVAIL_ENTRIES
CTASSERT(sizeof(struct pcie_ram_range) ==
    PCIE_RAM_RANGE_WORDS * sizeof(uint64_t));
static struct pcie_ram_range pcie_device_mappings_ram[
    PCIE_RAM_WORDS_MAX / PCIE_RAM_RANGE_WORDS];
static u_int pcie_device_mappings_nram;

/*
 * The ranges that drivers keep (pcie_kept_ranges.h): read at every mapping
 * with no lock, changed under a spin mutex, so that a reader never waits for
 * a writer that an interrupt has preempted.  The table is global: it holds no
 * state of a host bridge.
 *
 * The mutex is set up at SI_SUB_LOCK, with the other locks of the kernel, so
 * no call to pcie_keep_range() or pcie_release_range() may come
 * before that; both assert it.  A reader needs no mutex and works at any time.
 */
static struct pcie_kept pcie_kept;
static struct mtx pcie_kept_mtx;
MTX_SYSINIT(pcie_kept, &pcie_kept_mtx, "pcie kept ranges", MTX_SPIN);

/* What the boot found, said on the console once it can speak. */
static u_int pcie_say_mask;
static struct pcie_machine pcie_machine;
static char pcie_bad_word[PCIE_ENABLE_WORD_MAX];
/* The machine reported no RAM: the mappings stay off, and the boot says so. */
static bool pcie_no_ram;

/*
 * The architecture's names for the attributes that the rule tells apart,
 * taken once at boot, before the mappings are on.
 */
static struct pcie_attrs pcie_attrs;

/*
 * The framework registers one platform of its own, which claims nothing and
 * detects nothing: so that the set of platforms is never empty, and a kernel
 * for an architecture that no platform registers on links, and resolves every
 * bridge as it was asked.
 */
static const struct pcie_platform pcie_platform_none = {
	.name = "none",
};
PCIE_PLATFORM(pcie_platform_none);

/* The attribute that no architecture has, for those that give none. */
#define	PCIE_ATTR_NONE	(-1)

/*
 * An architecture that has no provider has no mapping that the rule changes:
 * these defaults match no attribute and give no RAM.  Its provider's own
 * definitions replace them.
 */
__weak_symbol void
pcie_machdep_attrs(struct pcie_attrs *a)
{

	a->uncacheable = a->write_combining = a->write_back = PCIE_ATTR_NONE;
	a->device = a->device_bulk = a->device_np = PCIE_ATTR_NONE;
	a->window_read = PCIE_ATTR_NONE;
}

__weak_symbol u_int
pcie_machdep_ram_map(uint64_t *words __unused, u_int max __unused)
{

	return (0);
}

int
pcie_device_mappings_active(void)
{

	return (pcie_device_mappings_state);
}

/*
 * A CPU that a panic or the debugger has stopped in the middle of a change of
 * the kept ranges leaves the table unreadable: a reader that asks this gives
 * up and takes the range for kept, rather than wait for ever.
 */
static bool
pcie_kept_stopped(void *arg __unused)
{

	return (KERNEL_PANICKED() || kdb_active);
}

/* The range of one mapping, as the rule is asked about it. */
struct pcie_range {
	vm_paddr_t	pa;
	vm_size_t	size;
};

/* Is the range RAM, or kept by a driver?  Then it is not a window. */
static bool
pcie_range_left_alone(void *arg)
{
	const struct pcie_range *range = arg;

	return (pcie_ram_overlaps(pcie_device_mappings_ram,
	    pcie_device_mappings_nram, range->pa, range->size) ||
	    pcie_kept_overlaps_stoppable(&pcie_kept, range->pa, range->size,
	    pcie_kept_stopped, NULL));
}

static vm_memattr_t
pcie_memattr_of(vm_paddr_t pa, vm_size_t size, vm_memattr_t attr,
    bool window_page, enum pcie_mapping_access access)
{
	struct pcie_range range = { .pa = pa, .size = size };

	return (pcie_memattr_decide(pcie_device_mappings_state, &pcie_attrs,
	    attr, access, window_page, pcie_range_left_alone, &range));
}

int
pcie_keep_range(vm_paddr_t pa, vm_size_t size)
{
	enum pcie_kept_result r;

	KASSERT(mtx_initialized(&pcie_kept_mtx),
	    ("pcie_keep_range: before SI_SUB_LOCK"));
	mtx_lock_spin(&pcie_kept_mtx);
	r = pcie_kept_add(&pcie_kept, pa, size);
	pcie_kept_count_shown = pcie_kept_count(&pcie_kept);
	mtx_unlock_spin(&pcie_kept_mtx);
	return (pcie_kept_errno(r));
}

int
pcie_release_range(vm_paddr_t pa, vm_size_t size)
{
	enum pcie_kept_result r;

	KASSERT(mtx_initialized(&pcie_kept_mtx),
	    ("pcie_release_range: before SI_SUB_LOCK"));
	mtx_lock_spin(&pcie_kept_mtx);
	r = pcie_kept_remove(&pcie_kept, pa, size);
	pcie_kept_count_shown = pcie_kept_count(&pcie_kept);
	mtx_unlock_spin(&pcie_kept_mtx);
	return (pcie_kept_errno(r));
}

vm_memattr_t
pcie_memattr(vm_paddr_t pa, vm_size_t size, vm_memattr_t attr)
{

	return (pcie_memattr_of(pa, size, attr, false,
	    PCIE_ACCESS_READ_WRITE));
}

vm_memattr_t
pcie_page_memattr(vm_paddr_t pa, vm_memattr_t attr,
    enum pcie_mapping_access access)
{

	return (pcie_memattr_of(pa, PAGE_SIZE, attr, true, access));
}

/*
 * The kernel pmap lock serializes changes on both architectures.  Capture
 * the kept ranges once so a release between passes cannot split a prepared
 * run.  Never hold the writer spin lock across a page table allocation.
 */
static struct pcie_kept pcie_change_kept;
static bool pcie_change_stopped;

static void
pcie_change_snapshot(void)
{

	pcie_change_stopped = pcie_kept_stopped(NULL);
	if (pcie_change_stopped || !mtx_initialized(&pcie_kept_mtx))
		return;
	mtx_lock_spin(&pcie_kept_mtx);
	pcie_change_kept = pcie_kept;
	mtx_unlock_spin(&pcie_kept_mtx);
}

/* The attribute the rule gives one page of the kernel's. */
static int
pcie_page_attr(uint64_t pa, int attr)
{
	bool left_alone;

	left_alone = pcie_change_stopped ||
	    pcie_ram_overlaps(pcie_device_mappings_ram,
	    pcie_device_mappings_nram, pa, PAGE_SIZE) ||
	    pcie_kept_overlaps(&pcie_change_kept, pa, PAGE_SIZE);
	return (pcie_memattr_policy(&pcie_attrs, attr, PCIE_ACCESS_READ_WRITE,
	    left_alone, false));
}

int
pcie_change_attr(void (*lock)(void), void (*unlock)(void),
    bool (*kextract)(uint64_t va, uint64_t *pa),
    int (*change)(uint64_t va, uint64_t size, int attr, bool prepare),
    uint64_t va, uint64_t size, int attr)
{
	const struct pcie_change_ops ops = { .lock = lock, .unlock = unlock,
	    .kextract = kextract, .page_attr = pcie_page_attr,
	    .snapshot = pcie_change_snapshot, .change = change };

	/* Off, or an attribute that the rule never changes: one change. */
	return (pcie_change_locked(&ops, pcie_device_mappings_state &&
	    pcie_attr_may_change(&pcie_attrs, attr, PCIE_ACCESS_READ_WRITE,
	    false), va, size, attr));
}

/*
 * Called by the architecture's boot, after its RAM map is known and before
 * the console and the first mapping of a window, so that every mapping sees
 * the answer: it asks the platforms, reads the knob and takes the RAM map.
 * The console does not exist yet, so what is to be said is kept for
 * pcie_device_mappings_say().
 */
void
pcie_device_mappings_init(void)
{
	struct pcie_resolved r;
	enum pcie_enable enable;
	char word[PCIE_ENABLE_WORD_MAX];
	bool known;

	pcie_device_mappings_nram = pcie_ram_normalize(
	    pcie_device_mappings_ram, pcie_machdep_ram_map(
	    (uint64_t *)pcie_device_mappings_ram, PCIE_RAM_WORDS_MAX) /
	    PCIE_RAM_RANGE_WORDS);
	word[0] = '\0';
	if (!TUNABLE_STR_FETCH(PCIE_ENABLE_TUNABLE, word, sizeof(word)))
		word[0] = '\0';
	enable = pcie_enable_parse(word, &known);
	if (!known)
		strlcpy(pcie_bad_word, word, sizeof(pcie_bad_word));
	pcie_machine = pcie_machine_scan();
	r = pcie_device_mappings_resolve(pcie_machine.nclaims != 0,
	    enable, known);
	/* A machine that reports no RAM has none to leave alone. */
	if (r.active && !pcie_device_mappings_usable(r.active,
	    pcie_device_mappings_nram)) {
		r.active = false;
		pcie_no_ram = true;
	}
	pcie_machdep_attrs(&pcie_attrs);
	pcie_device_mappings_state = r.active;
	strlcpy(pcie_device_mappings_enable, pcie_enable_word(r.enable),
	    sizeof(pcie_device_mappings_enable));
	pcie_say_mask = pcie_say(&r, pcie_machine.nclaims != 0,
	    pcie_machine.cannot_tell != NULL);
}

/* The lines of the boot, once the console speaks. */
static void
pcie_device_mappings_say(void *arg __unused)
{

	if (pcie_no_ram)
		printf("Device mappings of PCIe windows: this machine reports "
		    "no RAM, so the rule would take the kernel's own memory "
		    "for a window; they stay off\n");
	if (pcie_say_mask & PCIE_SAY_CANNOT_TELL)
		printf(PCIE_UNKNOWN_FMT, pcie_machine.cannot_tell);
	if (pcie_say_mask & PCIE_SAY_UNKNOWN_VALUE)
		printf(PCIE_UNKNOWN_WORD_FMT, pcie_bad_word,
		    PCIE_ENABLE_VALUES);
	if (pcie_say_mask & PCIE_SAY_REFUSED)
		printf(PCIE_REFUSED_FMT, pcie_machine.first_claim);
	if (pcie_say_mask & PCIE_SAY_FORCED_ON)
		printf("Device mappings of PCIe windows: forced on by "
		    PCIE_ENABLE_TUNABLE "\n");
	if (pcie_say_mask & PCIE_SAY_PLATFORM_ON)
		printf(PCIE_PLATFORM_ON_FMT, pcie_machine.first_claim,
		    pcie_machine.nclaims);
}
SYSINIT(pcie_device_mappings_say, SI_SUB_TUNABLES, SI_ORDER_ANY,
    pcie_device_mappings_say, NULL);
