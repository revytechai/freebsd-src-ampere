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

#include <sys/types.h>

/* The attributes that the policy tells apart, as the kernel names them. */
struct pcie_attrs {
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
pcie_memattr_policy(const struct pcie_attrs *a, int attr,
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
pcie_attr_may_change(const struct pcie_attrs *a, int attr,
    bool window_page)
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
    bool window_page, pcie_left_alone_t left_alone, void *arg)
{

	if (!active)
		return (attr);
	if (!pcie_attr_may_change(a, attr, window_page))
		return (attr);
	return (pcie_memattr_policy(a, attr, left_alone(arg), window_page));
}

/*
 * Is "attr" one of the Device attributes?  A Realm guest maps a device as
 * non-secure shared, whatever the Device attribute it was given by the rule.
 */
static __inline bool
pcie_is_device(const struct pcie_attrs *a, int attr)
{

	return (attr == a->device || attr == a->device_bulk ||
	    attr == a->device_np);
}

#endif	/* _DEV_PCI_PCIE_ATTR_RULE_H_ */
