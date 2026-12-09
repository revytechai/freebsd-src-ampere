/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The Device mappings of PCIe windows and their knob; see
 * pcie_device_mappings(4).
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/kdb.h>
#include <sys/lock.h>
#include <sys/mutex.h>
#include <sys/physmem.h>
#include <sys/sysctl.h>

#include <vm/vm.h>
#include <vm/vm_param.h>

#include <machine/md_var.h>
#include <machine/vm.h>

#include "pcie_device_mappings.h"
#include "pcie_kept_ranges.h"

SYSCTL_NODE(_machdep, OID_AUTO, pcie_device_mappings,
    CTLFLAG_RD | CTLFLAG_MPSAFE, 0,
    "Device mappings of PCIe windows; see " ARM64_PCIE_PLATFORM_DOC);

/* The value of the knob in effect, as its word. */
static char pcie_device_mappings_enable[ARM64_PCIE_ENABLE_WORD_MAX];
SYSCTL_STRING(_machdep_pcie_device_mappings, OID_AUTO, enable, CTLFLAG_RD,
    pcie_device_mappings_enable, sizeof(pcie_device_mappings_enable),
    "Device mappings of PCIe windows; the accepted words are in "
    "enable_values");

SYSCTL_CONST_STRING(_machdep_pcie_device_mappings, OID_AUTO, enable_values,
    CTLFLAG_RD, ARM64_PCIE_ENABLE_VALUES,
    "The words that enable accepts, as the loader tunable");

static bool pcie_device_mappings_state;
SYSCTL_BOOL(_machdep_pcie_device_mappings, OID_AUTO, active, CTLFLAG_RD,
    &pcie_device_mappings_state, 0,
    "Whether the Device mappings of PCIe windows are in effect");

/*
 * The RAM map, taken before any driver can map a BAR, and made searchable:
 * sorted, with no empty range and none that overlaps another (see
 * arm64_pcie_ram_normalize()), so that a mapping asks it with a binary
 * search.  It is taken as physmem_all() returns it: nram words, the start and
 * the end of each range (twice the number of ranges).  The room is the one
 * that the kernel keeps for its own list of physical segments, and
 * physmem_all() refuses a map that does not fit with its own panic, so no
 * range is dropped quietly.
 */
#define	PCIE_RAM_WORDS_MAX	PHYS_AVAIL_ENTRIES
CTASSERT(sizeof(struct arm64_pcie_ram_range) ==
    ARM64_PCIE_RAM_RANGE_WORDS * sizeof(vm_paddr_t));
static struct arm64_pcie_ram_range pcie_device_mappings_ram[
    PCIE_RAM_WORDS_MAX / ARM64_PCIE_RAM_RANGE_WORDS];
static u_int pcie_device_mappings_nram;

/*
 * The ranges that drivers keep (pcie_kept_ranges.h): read at every mapping
 * with no lock, changed under a spin mutex, so that a reader never waits for
 * a writer that an interrupt has preempted.  The table is global: it holds no
 * state of a host bridge.
 *
 * The mutex is set up at SI_SUB_LOCK, with the other locks of the kernel, so
 * no call to arm64_pcie_keep_range() or arm64_pcie_release_range() may come
 * before that; both assert it.  A reader needs no mutex and works at any time.
 */
static struct arm64_pcie_kept pcie_kept;
static struct mtx pcie_kept_mtx;
MTX_SYSINIT(pcie_kept, &pcie_kept_mtx, "pcie kept ranges", MTX_SPIN);
static u_int pcie_kept_count;
static u_int pcie_kept_max = ARM64_PCIE_KEPT_RANGES_MAX;
SYSCTL_UINT(_machdep_pcie_device_mappings, OID_AUTO, kept_ranges, CTLFLAG_RD,
    &pcie_kept_count, 0, "Ranges that drivers keep as they asked for them");
SYSCTL_UINT(_machdep_pcie_device_mappings, OID_AUTO, kept_ranges_max,
    CTLFLAG_RD, &pcie_kept_max, 0, "The most ranges that drivers can keep");

/* What the boot found, said on the console once it can speak. */
static u_int pcie_say;
static struct arm64_pcie_machine pcie_machine;
static char pcie_bad_word[ARM64_PCIE_ENABLE_WORD_MAX];

/* The attributes that the rule tells apart are as many as it has, not fewer. */
CTASSERT(__builtin_popcount((1U << VM_MEMATTR_UNCACHEABLE) |
    (1U << VM_MEMATTR_WRITE_COMBINING) | (1U << VM_MEMATTR_WRITE_BACK) |
    (1U << VM_MEMATTR_DEVICE) | (1U << VM_MEMATTR_DEVICE_BULK) |
    (1U << VM_MEMATTR_DEVICE_NP)) ==
    sizeof(struct arm64_pcie_attrs) / sizeof(int));

static const struct arm64_pcie_attrs pcie_attrs = {
	.uncacheable = VM_MEMATTR_UNCACHEABLE,
	.write_combining = VM_MEMATTR_WRITE_COMBINING,
	.write_back = VM_MEMATTR_WRITE_BACK,
	.device = VM_MEMATTR_DEVICE,
	.device_bulk = VM_MEMATTR_DEVICE_BULK,
	.device_np = VM_MEMATTR_DEVICE_NP,
};

int
arm64_pcie_device_mappings_active(void)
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

static vm_memattr_t
pcie_memattr(vm_paddr_t pa, vm_size_t size, vm_memattr_t attr,
    bool window_page)
{

	bool left_alone;

	/* The mappings are off: no work at all. */
	if (!pcie_device_mappings_state)
		return (attr);
	/* An attribute that the rule never changes needs no scan. */
	if (!arm64_pcie_attr_may_change(&pcie_attrs, attr, window_page))
		return (attr);
	/* RAM, and the ranges that drivers keep, are not windows. */
	left_alone = arm64_pcie_ram_overlaps(pcie_device_mappings_ram,
	    pcie_device_mappings_nram, pa, size) ||
	    arm64_pcie_kept_overlaps_stoppable(&pcie_kept, pa, size,
	    pcie_kept_stopped, NULL);
	return (arm64_pcie_memattr_policy(&pcie_attrs, attr, left_alone,
	    window_page));
}

int
arm64_pcie_keep_range(vm_paddr_t pa, vm_size_t size)
{
	enum arm64_pcie_kept_result r;

	KASSERT(mtx_initialized(&pcie_kept_mtx),
	    ("arm64_pcie_keep_range: before SI_SUB_LOCK"));
	mtx_lock_spin(&pcie_kept_mtx);
	r = arm64_pcie_kept_add(&pcie_kept, pa, size);
	pcie_kept_count = arm64_pcie_kept_count(&pcie_kept);
	mtx_unlock_spin(&pcie_kept_mtx);
	return (arm64_pcie_kept_errno(r));
}

int
arm64_pcie_release_range(vm_paddr_t pa, vm_size_t size)
{
	enum arm64_pcie_kept_result r;

	KASSERT(mtx_initialized(&pcie_kept_mtx),
	    ("arm64_pcie_release_range: before SI_SUB_LOCK"));
	mtx_lock_spin(&pcie_kept_mtx);
	r = arm64_pcie_kept_remove(&pcie_kept, pa, size);
	pcie_kept_count = arm64_pcie_kept_count(&pcie_kept);
	mtx_unlock_spin(&pcie_kept_mtx);
	return (arm64_pcie_kept_errno(r));
}

int
arm64_pcie_attr_is_device(vm_memattr_t attr)
{

	return (arm64_pcie_is_device(&pcie_attrs, attr));
}

vm_memattr_t
arm64_pcie_memattr(vm_paddr_t pa, vm_size_t size, vm_memattr_t attr)
{

	return (pcie_memattr(pa, size, attr, false));
}

vm_memattr_t
arm64_pcie_page_memattr(vm_paddr_t pa, vm_memattr_t attr)
{

	return (pcie_memattr(pa, PAGE_SIZE, attr, true));
}

/*
 * Called from initarm(), after the bus method and the RAM map are known and
 * before the console and the first mapping of a window, so that every mapping
 * sees the answer: it asks the platforms, reads the knob and takes the RAM
 * map.  The console does not exist yet, so what is to be said is kept for
 * pcie_device_mappings_say().
 */
void
arm64_pcie_device_mappings_init(void)
{
	struct arm64_pcie_resolved r;
	enum arm64_pcie_enable enable;
	char word[ARM64_PCIE_ENABLE_WORD_MAX];
	bool known;

	pcie_device_mappings_nram = arm64_pcie_ram_normalize(
	    pcie_device_mappings_ram, physmem_all(
	    (vm_paddr_t *)pcie_device_mappings_ram,
	    PCIE_RAM_WORDS_MAX) / ARM64_PCIE_RAM_RANGE_WORDS);
	word[0] = '\0';
	if (!TUNABLE_STR_FETCH(ARM64_PCIE_ENABLE_TUNABLE, word, sizeof(word)))
		word[0] = '\0';
	enable = arm64_pcie_enable_parse(word, &known);
	if (!known)
		strlcpy(pcie_bad_word, word, sizeof(pcie_bad_word));
	pcie_machine = arm64_pcie_machine_scan();
	r = arm64_pcie_device_mappings_resolve(pcie_machine.nclaims != 0,
	    enable, known);
	pcie_device_mappings_state = r.active;
	strlcpy(pcie_device_mappings_enable, arm64_pcie_enable_word(r.enable),
	    sizeof(pcie_device_mappings_enable));
	pcie_say = arm64_pcie_say(&r, pcie_machine.nclaims != 0,
	    pcie_machine.cannot_tell != NULL);
}

/* The lines of the boot, once the console speaks. */
static void
pcie_device_mappings_say(void *arg __unused)
{

	if (pcie_say & ARM64_PCIE_SAY_CANNOT_TELL)
		printf(ARM64_PCIE_UNKNOWN_FMT, pcie_machine.cannot_tell);
	if (pcie_say & ARM64_PCIE_SAY_UNKNOWN_VALUE)
		printf(ARM64_PCIE_ENABLE_TUNABLE "=\"%s\" is not one of "
		    "\"%s\": it is taken for " ARM64_PCIE_ENABLE_WORD_AUTO "\n",
		    pcie_bad_word, ARM64_PCIE_ENABLE_VALUES);
	if (pcie_say & ARM64_PCIE_SAY_REFUSED)
		printf(ARM64_PCIE_REFUSED_FMT, pcie_machine.first_claim);
	if (pcie_say & ARM64_PCIE_SAY_FORCED_ON)
		printf("Device mappings of PCIe windows: forced on by "
		    ARM64_PCIE_ENABLE_TUNABLE "\n");
	if (pcie_say & ARM64_PCIE_SAY_PLATFORM_ON)
		printf("%s: PCIe windows are Device mappings, kernel alignment "
		    "faults on write-combining windows are emulated "
		    "(%u platform(s) claim this machine)\n",
		    pcie_machine.first_claim, pcie_machine.nclaims);
}
SYSINIT(pcie_device_mappings_say, SI_SUB_TUNABLES, SI_ORDER_ANY,
    pcie_device_mappings_say, NULL);
