/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Forced device mappings: the memory attribute policy of the PCIe
 * mappings of a platform that needs it.  Pure functions, with the
 * attribute values and the RAM map passed in, so that the policy can be
 * tested from userland.
 *
 * The policy applies where the quirk pcie_device_mappings is in effect:
 * a write with discontiguous byte enables to a Normal (write-combining)
 * mapping can go to the wrong address on such a platform, so the
 * mappings of the device windows are not Normal.
 *
 * With the policy in effect, a request for write-combining is Normal
 * non-cacheable: the address of the mapping is not known where the
 * request is made, and a write with discontiguous byte enables to a
 * Normal (write-combining) mapping can go to the wrong address on such a
 * platform.  Outside the windows, and with the policy off, every attribute
 * is left as it was asked for.  Inside a window an uncacheable or
 * write-combining kernel request (see lkpi_pcie_mappings_memattr()) becomes
 * Device-nGnRE, a program's Device or write-combining request (see
 * lkpi_pcie_mappings_user_memattr()) becomes uncacheable, because a
 * program's unaligned access to Device memory is a SIGBUS that the kernel
 * cannot emulate, and every other attribute is left as asked.
 *
 * Every function that takes a "get_active" callback reads the state in
 * effect exactly once, into a local, and decides from that one value.
 */

#ifndef	_LINUXKPI_LINUX_PCIE_MAPPINGS_H_
#define	_LINUXKPI_LINUX_PCIE_MAPPINGS_H_

#include <sys/types.h>
#include <sys/platform_quirks.h>

/*
 * The policy of the forced mappings: in effect or not.  There is one
 * policy, and it is the one of the platform: the registry decides whether
 * it is in effect, and the operator can ask for it where the platform does
 * not need it.  The scope of a mapping (the kernel's own, or a program's)
 * is given where the mapping is made, so that the policy cannot reach a
 * program's mapping.
 */
enum lkpi_pcie_mappings_mode {
	LKMAP_MODE_OFF = 0,	/* the policy does not apply */
	LKMAP_MODE_KERNEL = 1	/* the policy applies to the kernel's own */
};

/*
 * Whose mapping it is.
 *
 *  - a kernel mapping is Device-nGnRE in a device window;
 *  - inside a device window a program's mapping is never Device: an
 *    unaligned access of a program to Device memory is a SIGBUS that the
 *    kernel cannot emulate, so a Device request is uncacheable there;
 *  - the pages of vmap_pfn() keep the Device they asked for: they are the
 *    kernel's pages, mapped for a program, and the erratum is not worked
 *    around for them.
 */
enum lkpi_pcie_mappings_scope {
	LKMAP_SCOPE_KERNEL = 0,	/* a mapping of the kernel */
	LKMAP_SCOPE_USER = 1,	/* a program's: not Device in a window */
	LKMAP_SCOPE_VMAP = 2	/* the pages of vmap_pfn(): Device is kept */
};

/*
 * The mode of the policy: the state in effect, once.
 */
static __inline int
lkpi_pcie_mappings_mode(int active)
{

	return (active ? LKMAP_MODE_KERNEL : LKMAP_MODE_OFF);
}

/*
 * Does [pa, pa + size) overlap [start, end)?  Overflow-safe.  An empty
 * range on either side overlaps nothing.
 */
static __inline int
lkpi_pcie_mappings_overlap(uint64_t pa, uint64_t size, uint64_t start,
    uint64_t end)
{
	if (size == 0 || start >= end)
		return (0);
	return (pa < end && (pa >= start || size > start - pa));
}

/*
 * Does [pa, pa + size) overlap RAM?  "ram" is nram start/end pairs, as
 * physmem_all() returns them.  RAM is never a PCIe window.
 */
static __inline int
lkpi_pcie_mappings_in_ram(uint64_t pa, uint64_t size, const uint64_t *ram,
    u_int nram)
{
	u_int i;

	for (i = 0; i + 1 < nram; i += 2)
		if (lkpi_pcie_mappings_overlap(pa, size, ram[i], ram[i + 1]))
			return (1);
	return (0);
}

/*
 * Is [pa, pa + size) in a device window of the platform?  "windows" are
 * the nwindows windows of the registry row of the platform that is
 * running.  A platform whose windows are not known gives none (NULL):
 * every range that is not RAM is then taken for a window, the safe answer.
 * A range that overlaps RAM is never in a window.
 */
static __inline int
lkpi_pcie_mappings_range(uint64_t pa, uint64_t size, const uint64_t *ram,
    u_int nram, const struct platform_window *windows, size_t nwindows)
{
	size_t i;

	if (size == 0 || lkpi_pcie_mappings_in_ram(pa, size, ram, nram))
		return (0);
	if (windows == NULL)
		return (1);
	for (i = 0; i < nwindows; i++)
		if (lkpi_pcie_mappings_overlap(pa, size, windows[i].start,
		    windows[i].end))
			return (1);
	return (0);
}

/*
 * The three attributes the policy chooses between (VM_MEMATTR_*), and
 * the device windows of the platform the policy is made for (NULL: every
 * range that is not RAM).
 */
struct lkpi_pcie_mappings_attrs {
	int uc;		/* uncacheable */
	int wc;		/* write-combining */
	int dev;	/* Device-nGnRE */
	const struct platform_window *windows;	/* the device windows */
	size_t nwindows;
};

/*
 * The attribute to map pa..pa+size with, when the caller asked for
 * "attr".  The mode is the policy in effect and the scope says whose
 * mapping it is.  Only uncacheable and write-combining requests are
 * changed, and only when the policy is in effect.  In a device window a
 * kernel mapping is Device, and a program's mapping is uncacheable: a
 * program's unaligned access to Device memory is a SIGBUS that the kernel
 * cannot emulate.  The result is stable: asking again with the result
 * returns it.
 */
static __inline int
lkpi_pcie_mappings_memattr(int mode, int scope, uint64_t pa, uint64_t size,
    int attr, const struct lkpi_pcie_mappings_attrs *at, const uint64_t *ram,
    u_int nram)
{
	int in_window;

	if (mode == LKMAP_MODE_OFF)
		return (attr);
	in_window = lkpi_pcie_mappings_range(pa, size, ram, nram, at->windows,
	    at->nwindows);
	if (scope == LKMAP_SCOPE_KERNEL) {
		/* A kernel mapping of a device window is Device. */
		if (!in_window || (attr != at->uc && attr != at->wc))
			return (attr);
		return (at->dev);
	}
	if (scope == LKMAP_SCOPE_USER) {
		/* In a device window a program's mapping is never Device. */
		if (!in_window)
			return (attr);
		if (attr == at->dev)
			return (at->uc);
		if (attr != at->wc)
			return (attr);
		return (at->uc);
	}
	/* LKMAP_SCOPE_VMAP: the Device that was asked for is kept. */
	if (!in_window || (attr != at->uc && attr != at->wc))
		return (attr);
	return (attr == at->wc ? at->uc : attr);
}

/*
 * The attribute a user mapping of pa..pa+size gets when it is asked for
 * "attr".  This is lkpi_pcie_mappings_memattr() with the scope of a
 * program: a Device request in a device window is uncacheable, because
 * the attribute an io_mapping records for its kernel mapping, which
 * io_mapping_map_user() asks for again, is Device there, and a program's
 * unaligned access to Device memory is a SIGBUS that the kernel cannot
 * emulate.  Kernel mappings never use this: a vmap_pfn() keeps the Device
 * it asks for.
 */
static __inline int
lkpi_pcie_mappings_user_memattr(int mode, uint64_t pa, uint64_t size,
    int attr, const struct lkpi_pcie_mappings_attrs *at, const uint64_t *ram,
    u_int nram)
{

	return (lkpi_pcie_mappings_memattr(mode, LKMAP_SCOPE_USER, pa, size,
	    attr, at, ram, nram));
}

/* ioremap_wc() / pgprot_writecombine(): Normal-NC where the policy is
 * in effect, else stock. */
static __inline int
lkpi_pcie_mappings_wc_attr(int mode, int stock_wc, int uc)
{
	return (mode != LKMAP_MODE_OFF ? uc : stock_wc);
}

/*
 * The attribute a kernel write-combining mapping of pa..pa+size really
 * gets: what ioremap_wc() asks for, after the policy.
 * io_mapping_init_wc() records this and maps with it, so the record is
 * the attribute in use.
 */
static __inline int
lkpi_pcie_mappings_ioremap_wc_attr(int mode, uint64_t pa, uint64_t size,
    const struct lkpi_pcie_mappings_attrs *at, const uint64_t *ram,
    u_int nram)
{
	return (lkpi_pcie_mappings_memattr(mode, LKMAP_SCOPE_KERNEL, pa, size,
	    lkpi_pcie_mappings_wc_attr(mode, at->wc, at->uc), at, ram, nram));
}

/*
 * The same decisions, reading the state in effect through "get_active"
 * exactly once.  These are what the kernel calls: a caller cannot make
 * two reads by mistake, and a test can count them.
 */
typedef int (*lkpi_pcie_mappings_active_fn)(void);

/*
 * The attribute for a mapping of pa..pa+size asked for with "attr".
 * The scope says whose mapping it is.
 */
static __inline int
lkpi_pcie_mappings_memattr_get(lkpi_pcie_mappings_active_fn get_active,
    uint64_t pa, uint64_t size, int attr, int scope,
    const struct lkpi_pcie_mappings_attrs *at, const uint64_t *ram,
    u_int nram)
{
	int mode;

	mode = lkpi_pcie_mappings_mode(get_active());
	return (lkpi_pcie_mappings_memattr(mode, scope, pa, size, attr, at,
	    ram, nram));
}

/* The attribute for a user mapping, see
 * lkpi_pcie_mappings_user_memattr(). */
static __inline int
lkpi_pcie_mappings_user_memattr_get(lkpi_pcie_mappings_active_fn get_active,
    uint64_t pa, uint64_t size, int attr,
    const struct lkpi_pcie_mappings_attrs *at, const uint64_t *ram,
    u_int nram)
{
	int mode;

	mode = lkpi_pcie_mappings_mode(get_active());
	return (lkpi_pcie_mappings_user_memattr(mode, pa, size, attr, at, ram,
	    nram));
}

/* The attribute for ioremap_wc() / io_mapping_init_wc(). */
static __inline int
lkpi_pcie_mappings_ioremap_wc_attr_get(lkpi_pcie_mappings_active_fn
    get_active, uint64_t pa, uint64_t size,
    const struct lkpi_pcie_mappings_attrs *at, const uint64_t *ram,
    u_int nram)
{
	int mode;

	mode = lkpi_pcie_mappings_mode(get_active());
	return (lkpi_pcie_mappings_ioremap_wc_attr(mode, pa, size, at, ram,
	    nram));
}

#endif	/* _LINUXKPI_LINUX_PCIE_MAPPINGS_H_ */
