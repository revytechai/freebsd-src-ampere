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

#include "alignpolicy.h"
#include "copyshape.h"
#include "holdtab.h"
#include "keepplan.h"
#include "seriesnames.h"
#include "units.h"
#include "writepat.h"

/* The version of the module, as the string and the parts. */
#define	PB_VERSION_MAJOR	2
#define	PB_VERSION_MINOR	5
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
/*
 * The mappings a run reads, each in a window of its own: write-combining,
 * uncacheable, and write-combining again for the sixteen-byte loads, which
 * stays a mapping that can write (never made read-only) and so keeps whatever
 * attribute the kernel gives such a mapping.
 */
#define	PB_ATTRS		3
/* The index of the window of the sixteen-byte load passes among them. */
#define	PB_ATTR_LDP16		2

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

/* The alignment classes of a copy: both ends at one place modulo sixteen, or not. */
enum pb_copy_class {
	PB_COPY_MATCHED,
	PB_COPY_MISMATCHED,
	PB_COPY_CLASSES,		/* keep last */
};

/* The rates of the copies of a class, KiB/s, and the accesses served for them. */
struct pb_copy_rates {
	uint64_t	kibps[PB_COPY_CLASSES];
	uint64_t	fixups[PB_COPY_CLASSES];
};

/* A mapping of a window is made read-only for the passes, and writable again. */
enum pb_view {
	PB_VIEW_READ,
	PB_VIEW_READ_WRITE,
};

/* The words of the status of the read view, and of what the kernel has. */
#define	PB_READ_VIEW_ON		"on"
#define	PB_READ_VIEW_ABSENT	"not run: this kernel has no read view of a window"
#define	PB_READ_VIEW_ERROR	"error: the read view of a mapping was refused"
#define	PB_COPY_FRAMEWORK_YES	"yes"
#define	PB_COPY_FRAMEWORK_NO	"no"
/* The words of the self-test. */
#define	PB_SELFTEST_NOT_RUN	"not run"
#define	PB_SELFTEST_OK		"ok"
#define	PB_SELFTEST_ABSENT	"not run: this kernel has no read view of a window"
#define	PB_SELFTEST_RAM_ACCEPTED "failed: a view of RAM was accepted"
#define	PB_SELFTEST_NO_MAP	"error: the window could not be mapped"
#define	PB_SELFTEST_NO_VIEW	"error: the read view of the window was refused"
#define	PB_SELFTEST_BARE_PROT	"failed: a bare change of protection made a read view writable"
#define	PB_SELFTEST_ATTR_WRITABLE "failed: a change of attribute made a read view writable"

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
	char		read_view[PB_STATUS_MAX];
	char		selftest[PB_STATUS_MAX];
	uint64_t	wc_stream_first_ldp16_kibps, wc_stream_second_ldp16_kibps;
	u_int		ldp16_windows_fresh;
	/* The copies out of a window, into it, and the fills of it, by class. */
	uint64_t	copy_fromio_kibps[PB_COPY_CLASSES];
	uint64_t	copy_toio_kibps[PB_COPY_CLASSES];
	uint64_t	copy_memset_kibps[PB_COPY_CLASSES];
	uint64_t	copy_fixups[PB_COPY_CLASSES];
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
	u_int		misaligned_ok;	/* 1: misaligned accesses were made */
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

/* The accesses the kernel served so far, or 0 where it does not count them. */
uint64_t	pb_fixups(void);
enum align_fixup	pb_fixup_state(void);

/* Reads through a window that cannot be written; pciebench_view.c. */
bool		pb_have_view(void);
int		pb_view_set(void *va, vm_size_t size, enum pb_view view);
uint64_t	pb_pass_ldp16(const void *base, vm_size_t size, bool *ran);
const char	*pb_copy_framework_word(void);
void		pb_copy_from_window(const void *base, vm_size_t size, void *ram,
		    struct pb_copy_rates *r);
/* The self-test of the kernel's refusals on the window named by the inputs. */
void		pb_selftest_run(vm_paddr_t pa, vm_size_t size);
int		pb_selftest(void);

/* The copies into a window, only with allow_write; pciebench_copyw.c. */
void		pb_copyw_run(void *window, vm_size_t size);

/* The cost of the mappings and of the loops; pciebench_cost.c. */
uint64_t	pb_now_ns(void);
uint64_t	pb_kibps(uint64_t bytes, uint64_t ns);
uint64_t	pb_unaligned(const void *base, vm_size_t size, u_int loads);
uint64_t	pb_map_cost(vm_paddr_t pa, vm_size_t size, vm_memattr_t attr,
		    u_int loops, int *error);
void		pb_ram_control(void *ram, vm_size_t size);

/* One run, with the lock of the module held; 0 or an errno, status says why. */
int	pb_run(void);

#endif	/* _PCIEBENCH_KMOD_H_ */
