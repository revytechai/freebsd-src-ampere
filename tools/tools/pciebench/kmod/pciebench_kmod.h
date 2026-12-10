/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The state of the probe: the inputs that the sysctl tree sets and the
 * results that it reads.  See pciebench(8).
 */

#ifndef _PCIEBENCH_KMOD_H_
#define	_PCIEBENCH_KMOD_H_

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/malloc.h>

#include <sys/bus.h>

#include <vm/vm.h>

#include "holdtab.h"
#include "keepplan.h"
#include "seriesnames.h"
#include "units.h"
#include "writepat.h"

/* The version of the module, as the string and the parts. */
#define	PB_VERSION_MAJOR	2
#define	PB_VERSION_MINOR	4
#define	PB_VERSION_PATCH	0
#define	PB_VERSION		__XSTRING(PB_VERSION_MAJOR) "."		\
				__XSTRING(PB_VERSION_MINOR) "."		\
				__XSTRING(PB_VERSION_PATCH)

/* The defaults of the inputs. */
#define	PB_SPAN_DEFAULT		(4U * 1024 * 1024)
#define	PB_MAP_LOOPS_DEFAULT	2000
/* The most that an input may ask: a bound on how long a run can block. */
#define	PB_SPAN_MAX		(64U * 1024 * 1024)
#define	PB_LOADS_MAX		(1U << 24)
#define	PB_MAP_LOOPS_MAX	(1U << 20)
/* The page operations (map or unmap, per page) one run may make in all. */
#define	PB_PAGE_OPS_MAX		(1U << 22)
/* The loops between two looks at the signals of the thread. */
#define	PB_SIGNAL_CHECK_EVERY	64
/* The longest name of a sysctl that is read. */
#define	PB_SYSCTL_NAME_MAX	96
/* The text of a selector and of the status. */
#define	PB_SEL_MAX		32
#define	PB_STATUS_MAX		192
/* The unaligned loop reads at this offset from an aligned address. */
#define	PB_UNALIGNED_OFFSET	1
/*
 * The sysctls of pcie_device_mappings, by suffix (seriesnames.h gives the node:
 * hw.pci.device_mappings, or machdep.pcie_device_mappings on the older kernel):
 * the count of emulated accesses, which only some architectures have, and
 * whether the mappings are on.
 */
#define	PB_FIXUPS_SUFFIX	"align_fixups"
#define	PB_ACTIVE_SUFFIX	"active"

/* The words of the attribute a mapping got, when the kernel cannot say. */
#define	PB_GRANTED_UNKNOWN	"unknown"
#define	PB_GRANTED_MAX		24
/* The attributes a run maps the BAR with, each in a window of its own. */
#define	PB_ATTRS		2

/*
 * The attribute that the write test asks for itself: an uncached, non-gathering
 * mapping.  Device on arm64; on x86 the one uncacheable attribute (PAT).  A
 * store through a write-combining or write-back mapping is never made.
 */
#ifdef __aarch64__
#define	PB_MEMATTR_DEVICE	VM_MEMATTR_DEVICE
#else
#define	PB_MEMATTR_DEVICE	VM_MEMATTR_UNCACHEABLE
#endif

/* What pcie_device_mappings is doing, as the module saw it at a run. */
enum pb_rule {
	PB_RULE_ABSENT,		/* the kernel has no such sysctl */
	PB_RULE_OFF,
	PB_RULE_ON,
};

struct pb_state {
	/* The inputs. */
	char		device[PB_SEL_MAX];
	int		bar;
	u_int		span;
	u_int		unaligned_loads;
	u_int		map_loops;
	enum pb_keep	keep;
	enum pb_write	allow_write;
	/* The results; a rate is in KiB per second, a time in picoseconds. */
	char		status[PB_STATUS_MAX];
	uint64_t	bar_length;
	u_int		rule;
	uint64_t	wc_stream_first_kibps, wc_stream_second_kibps;
	uint64_t	uc_stream_first_kibps, uc_stream_second_kibps;
	char		wc_granted[PB_GRANTED_MAX];
	char		uc_granted[PB_GRANTED_MAX];
	uint64_t	wc_memcpy_kibps, uc_memcpy_kibps;
	uint64_t	wc_unaligned_ps, wc_unaligned_fixups;
	uint64_t	wc_map_ps, uc_map_ps;
	uint64_t	ram_memcpy_kibps;
	/* The write test, only when allow_write is on; see pciebench_write.c. */
	char		write_status[PB_STATUS_MAX];
	uint64_t	write_mismatches;
	uint64_t	dev_write8_kibps, dev_write16_kibps;
	u_int		runs_done;
	u_int		fixups_present;	/* 1: the kernel counts emulated accesses */
	/* 1: the window of the mapping was read by no earlier run on its BAR. */
	u_int		wc_windows_fresh, uc_windows_fresh;
};

extern struct pb_state pb;
MALLOC_DECLARE(M_PCIEBENCH);

/*
 * The device, the physical address and the length of the BAR of the inputs,
 * after the checks that make a read safe; the topology lock is held.
 */
int	pb_find_bar(device_t *devp, vm_paddr_t *pa, vm_size_t *len);
/* Hold or release the range of the BAR of the inputs; pciebench_keep.c. */
int	pb_hold_set(enum pb_keep want);
bool	pb_hold_get(void);
void	pb_hold_release_all(void);

/* The stores of the write test; pciebench_write.c. */
void	pb_write_clear(void);
void	pb_write_run(device_t dev, vm_paddr_t pa, vm_size_t barlen,
	    vm_size_t size);

/* What the kernel says about the mappings of a window; pciebench_keep.c. */
bool	pb_have_keep(void);
void	pb_granted(const void *base, char *word, size_t len);
int	pb_keep_bar(vm_paddr_t pa, vm_size_t barlen);
int	pb_release_bar(vm_paddr_t pa, vm_size_t barlen);
const char	*pb_errno_word(int error);

/* One run, with the lock of the module held; 0 or an errno, status says why. */
int	pb_run(void);

#endif	/* _PCIEBENCH_KMOD_H_ */
