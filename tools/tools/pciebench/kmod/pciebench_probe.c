/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The measurements: a read-only probe of one prefetchable BAR of a display
 * device.  It maps the BAR with pmap_mapdev_attr() as write-combining and as
 * uncacheable, times aligned eight-byte loads and a memcpy() out of the
 * mapping, optionally an unaligned load loop on the write-combining mapping,
 * and the map and unmap of the BAR in a loop (the cost the rule adds to
 * pmap_kenter()).  It writes only with allow_write.  See pciebench(8).
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/module.h>
#include <sys/proc.h>
#include <sys/rman.h>
#include <sys/sx.h>
#include <sys/sysctl.h>
#include <sys/time.h>

#include <vm/vm.h>
#include <vm/pmap.h>

#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>

#include <sys/signalvar.h>

#include "pciebench_kmod.h"
#include "selector.h"
#include "stream.h"
#include "sysnum.h"
#include "window.h"

/* The runs made on each BAR, so that the windows are taken in turn per BAR. */
static struct window_cursor pb_cursors[WINDOW_CURSORS_MAX];

/* One mapping of the BAR: its address and its size. */
struct pb_map {
	void			*base;
	vm_size_t		size;
};

static void
pb_fail(const char *why)
{

	strlcpy(pb.status, why, sizeof(pb.status));
}

/*
 * Is a read of the device safe now: memory decoding is on and it is in power
 * state D0.  Configuration reads only; the topology lock is held.  Said again
 * before each phase of loads, because a driver can change either at any time.
 */
static bool
pb_device_ok(device_t dev)
{

	if ((pci_read_config(dev, PCIR_COMMAND, 2) & PCIM_CMD_MEMEN) == 0) {
		pb_fail("refused: memory decoding is off");
		return (false);
	}
	if (pci_get_powerstate(dev) != PCI_POWERSTATE_D0) {
		pb_fail("refused: device is not in power state D0");
		return (false);
	}
	return (true);
}

/*
 * The device, and the physical address and length of the BAR, that were asked
 * for, after the checks that make a read safe: a display device, a
 * prefetchable memory BAR, memory decoding on, power state D0.  The topology
 * lock is held, and stays held for the whole run, so that the device cannot be
 * detached under the loads.
 */
int
pb_find_bar(device_t *devp, vm_paddr_t *pa, vm_size_t *len)
{
	uint32_t domain, barval;
	uint8_t bus, slot, func;
	device_t dev;
	rman_res_t start, count, xstart;

	bus_topo_assert();
	if (!sel_fields_parse(pb.device, &domain, &bus, &slot, &func)) {
		pb_fail("refused: device is not domain:bus:slot:function");
		return (EINVAL);
	}
	dev = pci_find_dbsf(domain, bus, slot, func);
	if (dev == NULL) {
		pb_fail("refused: no such device");
		return (ENODEV);
	}
	if (pci_get_class(dev) != PCIC_DISPLAY) {
		pb_fail("refused: not a display device");
		return (EINVAL);
	}
	if (pb.bar < PCIR_BAR(0) || pb.bar > PCIR_BAR(5) ||
	    (pb.bar % sizeof(uint32_t)) != 0) {
		pb_fail("refused: bar is not a BAR register");
		return (EINVAL);
	}
	if (!pb_device_ok(dev))
		return (EBUSY);
	barval = pci_read_config(dev, pb.bar, 4);
	if (PCI_BAR_IO(barval) || (barval & PCIM_BAR_MEM_PREFETCH) == 0) {
		pb_fail("refused: not a prefetchable memory BAR");
		return (EINVAL);
	}
	if (bus_get_resource(dev, SYS_RES_MEMORY, pb.bar, &start, &count) != 0 ||
	    count == 0) {
		pb_fail("refused: the BAR has no resource");
		return (ENXIO);
	}
	if (bus_translate_resource(dev, SYS_RES_MEMORY, start, &xstart) != 0) {
		pb_fail("refused: the BAR address cannot be translated");
		return (ENXIO);
	}
	*devp = dev;
	*pa = (vm_paddr_t)xstart;
	*len = (vm_size_t)count;
	return (0);
}

/* A sysctl of the kernel that is a number of one, four or eight bytes. */
static bool
pb_read_sysctl(const char *name, uint64_t *out)
{
	uint64_t raw = 0;
	size_t len = sizeof(raw);
	char buf[PB_SYSCTL_NAME_MAX];

	strlcpy(buf, name, sizeof(buf));
	if (kernel_sysctlbyname(curthread, buf, &raw, &len, NULL, 0, NULL,
	    0) != 0)
		return (false);
	return (sysctl_number(&raw, len, out));
}

/* A sysctl of the series, under whichever node the kernel has it. */
static bool
pb_read_series(const char *suffix, uint64_t *out)
{
	char name[PB_SYSCTL_NAME_MAX];

	for (size_t which = 0; which < SERIES_PREFIXES; which++)
		if (series_name(name, sizeof(name), which, suffix) &&
		    pb_read_sysctl(name, out))
			return (true);
	return (false);
}

static enum pb_rule
pb_rule_state(void)
{
	uint64_t active;

	if (!pb_read_series(PB_ACTIVE_SUFFIX, &active))
		return (PB_RULE_ABSENT);
	return (active != 0 ? PB_RULE_ON : PB_RULE_OFF);
}

uint64_t
pb_fixups(void)
{
	uint64_t v;

	if (!pb_read_series(PB_FIXUPS_SUFFIX, &v)) {
		pb.fixups_present = 0;
		return (0);
	}
	pb.fixups_present = 1;
	return (v);
}

/* The rate of one aligned pass over a mapping; the sum is not kept. */
static uint64_t
pb_pass(const struct pb_map *m)
{
	uint64_t t0, t1;

	t0 = pb_now_ns();
	(void)stream_sum((const volatile uint64_t *)(uintptr_t)m->base,
	    m->size / STREAM_LOAD_BYTES);
	t1 = pb_now_ns();
	return (pb_kibps(m->size, t1 - t0));
}

/*
 * The rates of one mapping: the first pass over its window, the second pass
 * right after it, and memcpy() out of it.
 */
static void
pb_read_mapping(const struct pb_map *m, void *ram, uint64_t *first_kibps,
    uint64_t *second_kibps, uint64_t *memcpy_kibps)
{
	uint64_t t0, t1;

	*first_kibps = pb_pass(m);
	*second_kibps = pb_pass(m);
	t0 = pb_now_ns();
	memcpy(ram, m->base, m->size);
	t1 = pb_now_ns();
	*memcpy_kibps = pb_kibps(m->size, t1 - t0);
}

/* The results of a run that did not happen are not those of the one before. */
static void
pb_clear_results(void)
{

	pb.bar_length = 0;
	pb.fixups_present = 0;
	pb.misaligned_ok = 0;
	pb.rule = PB_RULE_ABSENT;
	pb_write_clear();
	pb.wc_windows_fresh = pb.uc_windows_fresh = pb.ldp16_windows_fresh = 0;
	strlcpy(pb.read_view, PB_READ_VIEW_ABSENT, sizeof(pb.read_view));
	pb.wc_stream_first_ldp16_kibps = pb.wc_stream_second_ldp16_kibps = 0;
	for (u_int c = 0; c < PB_COPY_CLASSES; c++)
		pb.copy_fromio_kibps[c] = pb.copy_toio_kibps[c] =
		    pb.copy_memset_kibps[c] = pb.copy_fixups[c] = 0;
	pb.wc_stream_first_kibps = pb.wc_stream_second_kibps = 0;
	pb.uc_stream_first_kibps = pb.uc_stream_second_kibps = 0;
	strlcpy(pb.wc_granted, PB_GRANTED_UNKNOWN, sizeof(pb.wc_granted));
	strlcpy(pb.uc_granted, PB_GRANTED_UNKNOWN, sizeof(pb.uc_granted));
	pb.wc_memcpy_kibps = pb.uc_memcpy_kibps = 0;
	pb.wc_unaligned_ps = pb.wc_unaligned_fixups = 0;
	pb.wc_map_ps = pb.uc_map_ps = 0;
	pb.ram_memcpy_kibps = 0;
}

/* Is the span times the loops more page operations than a run may make? */
static bool
pb_too_much(vm_size_t size)
{

	return ((uint64_t)(size / PAGE_SIZE) * pb.map_loops >
	    PB_PAGE_OPS_MAX);
}

/*
 * The first and the second pass of sixteen-byte loads over a mapping, in KiB
 * per second; 0 where the architecture has no such load.
 */
static void
pb_ldp16_passes(const struct pb_map *m)
{
	uint64_t t0, t1;
	bool ran;

	t0 = pb_now_ns();
	(void)pb_pass_ldp16(m->base, m->size, &ran);
	t1 = pb_now_ns();
	if (!ran)
		return;
	pb.wc_stream_first_ldp16_kibps = pb_kibps(m->size, t1 - t0);
	t0 = pb_now_ns();
	(void)pb_pass_ldp16(m->base, m->size, &ran);
	t1 = pb_now_ns();
	pb.wc_stream_second_ldp16_kibps = pb_kibps(m->size, t1 - t0);
}

/*
 * The mappings that are read by the passes of a window that cannot be written
 * are made read-only when the kernel has a view for that, and the word says
 * what happened.  Both or none: a mapping left writable is not a read view.
 */
static bool
pb_views_on(const struct pb_map *wc, const struct pb_map *uc)
{

	if (!pb_have_view()) {
		strlcpy(pb.read_view, PB_READ_VIEW_ABSENT, sizeof(pb.read_view));
		return (false);
	}
	if (pb_view_set(wc->base, wc->size, PB_VIEW_READ) != 0)
		goto refused;
	if (pb_view_set(uc->base, uc->size, PB_VIEW_READ) != 0) {
		(void)pb_view_set(wc->base, wc->size, PB_VIEW_READ_WRITE);
		goto refused;
	}
	strlcpy(pb.read_view, PB_READ_VIEW_ON, sizeof(pb.read_view));
	return (true);
refused:
	strlcpy(pb.read_view, PB_READ_VIEW_ERROR, sizeof(pb.read_view));
	return (false);
}

/*
 * The loads of one run: the three mappings, each in a window of its own, the
 * passes, the copies out of a window, the unaligned loop.  The mappings that are
 * read through a read view are made writable again, and all are unmapped, before
 * it returns.
 */
static int
pb_loads(device_t dev, vm_paddr_t pa, vm_size_t barlen, vm_size_t size,
    void *ram)
{
	struct pb_map wc, uc, ldp;
	struct pb_copy_rates rates;
	uint64_t nwin = barlen / size, prior, t0, t1, fix0;
	vm_paddr_t wc_pa, uc_pa, ldp_pa;
	bool known, view;
	int error = 0;

	/*
	 * This BAR's turn: the windows after the ones its earlier runs read.
	 * Each mapping says for itself whether its window is one no run has read
	 * (a turn that is not known is not fresh); the turn is counted only when
	 * the windows have been read.
	 */
	known = window_cursor_peek(pb_cursors, nitems(pb_cursors), pa, size,
	    &prior);
	pb.wc_windows_fresh = known &&
	    bar_window_fresh(prior, 0, PB_ATTRS, nwin) ? 1 : 0;
	pb.uc_windows_fresh = known &&
	    bar_window_fresh(prior, 1, PB_ATTRS, nwin) ? 1 : 0;
	pb.ldp16_windows_fresh = known &&
	    bar_window_fresh(prior, PB_ATTR_LDP16, PB_ATTRS, nwin) ? 1 : 0;
	wc_pa = pa + bar_window_index(prior, 0, PB_ATTRS, nwin) * size;
	uc_pa = pa + bar_window_index(prior, 1, PB_ATTRS, nwin) * size;
	ldp_pa = pa + bar_window_index(prior, PB_ATTR_LDP16, PB_ATTRS, nwin) *
	    size;
	wc.size = uc.size = ldp.size = size;
	wc.base = pmap_mapdev_attr(wc_pa, size, VM_MEMATTR_WRITE_COMBINING);
	uc.base = pmap_mapdev_attr(uc_pa, size, VM_MEMATTR_UNCACHEABLE);
	ldp.base = pmap_mapdev_attr(ldp_pa, size, VM_MEMATTR_WRITE_COMBINING);
	if (wc.base == NULL || uc.base == NULL || ldp.base == NULL) {
		if (wc.base != NULL)
			pmap_unmapdev(wc.base, size);
		if (uc.base != NULL)
			pmap_unmapdev(uc.base, size);
		if (ldp.base != NULL)
			pmap_unmapdev(ldp.base, size);
		pb_fail("error: the BAR could not be mapped");
		return (ENOMEM);
	}
	view = pb_views_on(&wc, &uc);
	pb_granted(wc.base, pb.wc_granted, sizeof(pb.wc_granted));
	pb_granted(uc.base, pb.uc_granted, sizeof(pb.uc_granted));
	/* Decoding and D0 are said again, with the mappings made, before loads. */
	if (!pb_device_ok(dev)) {
		error = EBUSY;
		goto out;
	}
	pb_read_mapping(&wc, ram, &pb.wc_stream_first_kibps,
	    &pb.wc_stream_second_kibps, &pb.wc_memcpy_kibps);
	pb_read_mapping(&uc, ram, &pb.uc_stream_first_kibps,
	    &pb.uc_stream_second_kibps, &pb.uc_memcpy_kibps);
	pb_ldp16_passes(&ldp);
	pb_copy_from_window(ldp.base, size, ram, &rates);
	for (u_int c = 0; c < PB_COPY_CLASSES; c++) {
		pb.copy_fromio_kibps[c] = rates.kibps[c];
		pb.copy_fixups[c] += rates.fixups[c];
	}
	window_cursor_done(pb_cursors, nitems(pb_cursors), pa, size);
	if (pb.unaligned_loads != 0 &&
	    align_unaligned_loop_allowed(pb_fixup_state())) {
		if (!pb_device_ok(dev)) {
			error = EBUSY;
			goto out;
		}
		fix0 = pb_fixups();
		t0 = pb_now_ns();
		(void)pb_unaligned(ldp.base, size, pb.unaligned_loads);
		t1 = pb_now_ns();
		pb.wc_unaligned_fixups = pb_fixups() - fix0;
		pb.wc_unaligned_ps = (t1 - t0) * UNIT_PS_PER_NS /
		    pb.unaligned_loads;
	}
out:
	if (view) {
		(void)pb_view_set(wc.base, size, PB_VIEW_READ_WRITE);
		(void)pb_view_set(uc.base, size, PB_VIEW_READ_WRITE);
	}
	pmap_unmapdev(wc.base, size);
	pmap_unmapdev(uc.base, size);
	pmap_unmapdev(ldp.base, size);
	return (error);
}

/* The loads and the map loops of one run; the caller keeps the range around it. */
static int
pb_measure(device_t dev, vm_paddr_t pa, vm_size_t barlen, vm_size_t size)
{
	void *ram;
	int error;

	pb.bar_length = barlen;
	pb.rule = pb_rule_state();
	ram = malloc(size, M_PCIEBENCH, M_WAITOK | M_ZERO);
	pb_ram_control(ram, size);
	error = pb_loads(dev, pa, barlen, size, ram);
	free(ram, M_PCIEBENCH);
	if (error != 0)
		return (error);
	pb_write_run(dev, pa, barlen, size);
	pb.wc_map_ps = pb_map_cost(pa, size, VM_MEMATTR_WRITE_COMBINING,
	    pb.map_loops, &error);
	if (error == 0)
		pb.uc_map_ps = pb_map_cost(pa, size, VM_MEMATTR_UNCACHEABLE,
		    pb.map_loops, &error);
	if (error == EINTR || error == ERESTART) {
		pb_fail("error: a signal ended the map loops; run again");
		return (error);
	}
	if (error != 0) {
		pb_fail("error: out of memory in the map loops; lower span");
		return (error);
	}
	pb.runs_done++;
	strlcpy(pb.status, "ok", sizeof(pb.status));
	return (0);
}

/* One run, with the topology lock and the lock of the module held. */
static int
pb_run_locked(void)
{
	struct pb_keep_plan plan;
	device_t dev;
	vm_paddr_t pa;
	vm_size_t barlen, size;
	int error, released;

	pb_clear_results();
	error = pb_find_bar(&dev, &pa, &barlen);
	if (error != 0)
		return (error);
	/* Each attribute reads a window of its own: the BAR must hold two. */
	size = bar_window_size(pb.span, barlen, PB_ATTRS, PAGE_SIZE);
	if (size < PAGE_SIZE) {
		snprintf(pb.status, sizeof(pb.status), "refused: the BAR is %ju "
		    "bytes; each of the %d mappings needs a window of its own of "
		    "at least a page (%d bytes); name a larger BAR with bar",
		    (uintmax_t)barlen, PB_ATTRS, PAGE_SIZE);
		return (EINVAL);
	}
	if (pb_too_much(size)) {
		snprintf(pb.status, sizeof(pb.status), "refused: span %ju bytes "
		    "times map_loops %u is more than %u page operations; lower "
		    "span or map_loops", (uintmax_t)size, pb.map_loops,
		    PB_PAGE_OPS_MAX);
		return (EINVAL);
	}
	plan = pb_keep_plan(pb_have_keep(), pb.keep);
	if (plan.refusal != NULL) {
		pb_fail(plan.refusal);
		return (EOPNOTSUPP);
	}
	if (plan.do_keep && (error = pb_keep_bar(pa, barlen)) != 0)
		return (error);
	error = pb_measure(dev, pa, barlen, size);
	if (plan.do_keep && (released = pb_release_bar(pa, barlen)) != 0) {
		pb_release_status(pb.status, sizeof(pb.status), error, released,
		    pb_errno_word(released));
		if (error == 0)
			error = released;
	}
	return (error);
}

int
pb_run(void)
{
	int error;

	bus_topo_lock();
	error = pb_run_locked();
	bus_topo_unlock();
	/* A run that did not finish has no results, not half of them. */
	if (error != 0)
		pb_clear_results();
	return (error);
}
