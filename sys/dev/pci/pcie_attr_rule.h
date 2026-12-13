/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The rule of the Device mappings of PCIe windows: which attribute a mapping
 * of a range gets, over the architecture's table of the attributes that the
 * rule tells apart.  Pure, so that it can be tested from userland.  See
 * pcie_device_mappings(4).
 */

#ifndef	_DEV_PCI_PCIE_ATTR_RULE_H_
#define	_DEV_PCI_PCIE_ATTR_RULE_H_

#include <sys/param.h>
#include <sys/types.h>

/* The attributes that the policy tells apart, as the kernel names them. */
struct pcie_attrs {
	int	uncacheable;	/* VM_MEMATTR_UNCACHEABLE */
	int	write_combining;	/* VM_MEMATTR_WRITE_COMBINING */
	int	write_back;	/* VM_MEMATTR_WRITE_BACK */
	int	device;		/* VM_MEMATTR_DEVICE */
	int	device_bulk;	/* VM_MEMATTR_DEVICE_BULK */
	int	device_np;	/* VM_MEMATTR_DEVICE_NP */
	/*
	 * The attribute of a mapping of a window that cannot be written: the
	 * architecture's non-cacheable Normal where it has one that is not
	 * its bulk Device attribute, else the bulk Device attribute.  One of
	 * the six above.
	 */
	int	window_read;
};

/*
 * What a mapping may do with the window it maps.  The attribute that the
 * rule gives a window follows the permission of the mapping, not the use
 * that is made of it: a mapping that can write is never given an attribute
 * that gathers, and one that cannot write cannot produce a gathered write.
 */
enum pcie_mapping_access {
	PCIE_ACCESS_READ_ONLY,
	PCIE_ACCESS_READ_WRITE
};

/* The access of a mapping that "writable" says can, or cannot, write. */
static __inline enum pcie_mapping_access
pcie_access_of(bool writable)
{

	return (writable ? PCIE_ACCESS_READ_WRITE : PCIE_ACCESS_READ_ONLY);
}

/*
 * The attribute of a mapping of "attr", where the Device mappings are in
 * effect: one rule, for every path that makes a mapping.  A range that is RAM
 * is never changed.  Of a range that is not RAM, uncacheable (a register
 * mapping) becomes Device, write-combining (a window that the caller asked to
 * be gathered) becomes the bulk Device attribute, which the kernel emulates,
 * or, for a mapping that cannot write ("access"), the architecture's read
 * attribute, and Device stays.  Write-back, which no device window asks for, is also
 * Device when the mapping is a page of a window ("window_page": a /dev/mem
 * or device pager page), and stays write-back for a mapping of the kernel's,
 * which maps firmware tables with it.  Anything else stays as it was asked.
 */
static __inline int
pcie_memattr_policy(const struct pcie_attrs *a, int attr,
    enum pcie_mapping_access access, bool in_ram, bool window_page)
{

	if (in_ram)
		return (attr);
	if (attr == a->uncacheable)
		return (a->device);
	if (attr == a->write_combining)
		return (access == PCIE_ACCESS_READ_ONLY ? a->window_read :
		    a->device_bulk);
	if (attr == a->write_back && window_page)
		return (a->device);
	return (attr);
}

/*
 * Can the rule change "attr" at all?  Of a mapping that is not RAM it
 * changes uncacheable, write-combining, and write-back for a page of a
 * window; any other attribute stays as it was asked, so the caller need not
 * look at the RAM map or the kept ranges to decide it.  The answer is the
 * same for both accesses: a write-combining request changes either way.
 */
static __inline bool
pcie_attr_may_change(const struct pcie_attrs *a, int attr,
    enum pcie_mapping_access access __unused, bool window_page)
{

	return (attr == a->uncacheable || attr == a->write_combining ||
	    (attr == a->write_back && window_page));
}

/* Is the range of a mapping RAM, or one that a driver keeps?  Asked lazily. */
typedef bool (*pcie_left_alone_t)(void *arg);

/*
 * The attribute of a mapping, the first thing every pmap hook asks: with the
 * mappings off, which is the state of every machine that no platform claims
 * and the knob does not force, it is the attribute asked for, whatever the
 * range, and the range is not looked at.  Where they are on, an attribute
 * that the rule never changes is returned with no look at the range either,
 * and only a change that can happen asks "left_alone" for the RAM map and the
 * kept ranges.
 */
static __inline int
pcie_memattr_decide(bool active, const struct pcie_attrs *a, int attr,
    enum pcie_mapping_access access, bool window_page,
    pcie_left_alone_t left_alone, void *arg)
{

	if (!active)
		return (attr);
	if (!pcie_attr_may_change(a, attr, access, window_page))
		return (attr);
	return (pcie_memattr_policy(a, attr, access, left_alone(arg),
	    window_page));
}

/*
 * The attribute of the page table entry of a mapping of a page of a window
 * whose own attribute is "attr", for the access of the mapping: the read
 * attribute where the page has the bulk one and the mapping cannot write,
 * else the page's own.  Asked at every entry that a pmap makes, so it looks
 * at no range: the bulk attribute is only ever a window page's.  An
 * attribute that a mapping that can write gets is never the read attribute
 * unless the page itself has it.
 */
static __inline int
pcie_pte_memattr(const struct pcie_attrs *a, int attr,
    enum pcie_mapping_access access)
{

	if (attr == a->device_bulk && access == PCIE_ACCESS_READ_ONLY)
		return (a->window_read);
	return (attr);
}

/*
 * The attribute of the page table entry of a mapping that can write a page of
 * a window whose own attribute is "attr".  A pager gives a page the attribute
 * of its object, or the one a driver asked for, with no rule applied; where
 * that is the read attribute (arm64's is the uncacheable one, which is also
 * what a driver gets from asking for its registers uncached), an entry that
 * can write it is Device, as the rule gives a register mapping, never the
 * read view.  "left_alone" is asked only then: a page that is RAM, or that a
 * driver keeps, is not a window and stays as it is.  Where the read attribute
 * is the bulk one (amd64) nothing is changed.
 */
static __inline int
pcie_pte_write_memattr(const struct pcie_attrs *a, int attr,
    pcie_left_alone_t left_alone, void *arg)
{

	if (attr != a->window_read || a->window_read == a->device_bulk ||
	    left_alone(arg))
		return (attr);
	return (a->device);
}

/*
 * Is [base, base + len) a range at all: not empty, and not past the end of
 * the address space?  A range that ends at its last byte is one.
 */
static __inline bool
pcie_window_range_valid(uint64_t base, uint64_t len)
{

	return (len != 0 && len - 1 <= ~(uint64_t)0 - base);
}

/* Do the pages of a window of "len" bytes at "base" belong to it alone? */
static __inline bool
pcie_window_fits_pages(uint64_t base, uint64_t len)
{

	return (pcie_window_range_valid(base, len) &&
	    (base & PAGE_MASK) == 0 && (len & PAGE_MASK) == 0);
}

/*
 * What a mapping of a window asks the rule for, when the read view of its
 * pages is not allowed (see below): a request for write-combining is taken
 * as a request for a register window, which is Device whatever the access,
 * so the pages of a mapping that cannot write have no read view either.  Any
 * other request is as it was.
 */
static __inline int
pcie_asked_for_view(const struct pcie_attrs *a, int asked, bool read_view_ok)
{

	return (!read_view_ok && asked == a->write_combining ?
	    a->uncacheable : asked);
}

/*
 * May a window have the read view of its pages?  If it fills them, yes.  If
 * it shares a page with a neighbour that it does not know, only if it is
 * prefetchable, which is the window's own promise that a read of what is in
 * it has no side effect: a read of a neighbour's register could.  A range
 * that is none has none.
 */
static __inline bool
pcie_window_read_view_allowed(uint64_t base, uint64_t len, bool prefetchable)
{

	return (pcie_window_range_valid(base, len) &&
	    (prefetchable || pcie_window_fits_pages(base, len)));
}

/*
 * May the mapping of the BAR at [base, base + len) have the read view of its
 * pages, for a mapping that "writable" says can write?  The permission is not
 * part of the answer: a BAR that shares a page with a neighbour that it does
 * not know gets none, whatever the mapping can do, so that a page of it that
 * is entered read-only later is not given the read attribute either.  What a
 * mapping that can write such a BAR asks for its pages is then Device, not
 * the bulk attribute.
 */
static __inline bool
pcie_bar_read_view_ok(bool writable, uint64_t base, uint64_t len,
    bool prefetchable)
{

	(void)writable;
	return (pcie_window_read_view_allowed(base, len, prefetchable));
}

#endif	/* _DEV_PCI_PCIE_ATTR_RULE_H_ */
