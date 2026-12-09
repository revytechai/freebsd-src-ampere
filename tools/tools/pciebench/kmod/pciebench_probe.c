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
 * mapping, optionally times an unaligned load loop on the write-combining
 * mapping (the one that an alignment emulation covers where it is on), and
 * times the map and unmap of the BAR in a loop (the cost the rule adds to
 * pmap_kenter()).  It never writes to the device.  See pciebench(8).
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

#include "pciebench_kmod.h"
#include "selector.h"
#include "stream.h"

/* One mapping of the BAR: its address and its size. */
struct pb_map {
	void			*base;
	vm_size_t		size;
};

static uint64_t
pb_now_ns(void)
{
	struct timespec ts;

	nanouptime(&ts);
	return ((uint64_t)ts.tv_sec * PB_NS_PER_SEC + (uint64_t)ts.tv_nsec);
}

/* A rate, in KiB per second, of bytes moved in a time; 0 for no time. */
static uint64_t
pb_kibps(uint64_t bytes, uint64_t ns)
{

	if (ns == 0)
		return (0);
	return (bytes / PB_KIB * PB_NS_PER_SEC / ns);
}

static void
pb_fail(const char *why)
{

	strlcpy(pb.status, why, sizeof(pb.status));
}

/*
 * The physical address and length of the BAR that was asked for, after the
 * checks that make a read safe: a display device, a prefetchable memory BAR,
 * memory decoding on, power state D0.  Configuration reads only.
 */
static int
pb_find_bar(vm_paddr_t *pa, vm_size_t *len)
{
	uint32_t domain, barval;
	uint8_t bus, slot, func;
	device_t dev;
	rman_res_t start, count, xstart;
	int error;

	if (!sel_fields_parse(pb.device, &domain, &bus, &slot, &func)) {
		pb_fail("refused: device is not domain:bus:slot:function");
		return (EINVAL);
	}
	error = 0;
	bus_topo_lock();
	dev = pci_find_dbsf(domain, bus, slot, func);
	if (dev == NULL) {
		pb_fail("refused: no such device");
		error = ENODEV;
	} else if (pci_get_class(dev) != PCIC_DISPLAY) {
		pb_fail("refused: not a display device");
		error = EINVAL;
	} else if ((pci_read_config(dev, PCIR_COMMAND, 2) &
	    PCIM_CMD_MEMEN) == 0) {
		pb_fail("refused: memory decoding is off");
		error = EBUSY;
	} else if (pci_get_powerstate(dev) != PCI_POWERSTATE_D0) {
		pb_fail("refused: device is not in power state D0");
		error = EBUSY;
	} else if (pb.bar < PCIR_BAR(0) || pb.bar > PCIR_BAR(5) ||
	    (pb.bar % sizeof(uint32_t)) != 0) {
		pb_fail("refused: bar is not a BAR register");
		error = EINVAL;
	} else {
		barval = pci_read_config(dev, pb.bar, 4);
		if (PCI_BAR_IO(barval) ||
		    (barval & PCIM_BAR_MEM_PREFETCH) == 0) {
			pb_fail("refused: not a prefetchable memory BAR");
			error = EINVAL;
		} else if (bus_get_resource(dev, SYS_RES_MEMORY, pb.bar,
		    &start, &count) != 0 || count == 0) {
			pb_fail("refused: the BAR has no resource");
			error = ENXIO;
		} else if (bus_translate_resource(dev, SYS_RES_MEMORY, start,
		    &xstart) != 0) {
			pb_fail("refused: the BAR address cannot be translated");
			error = ENXIO;
		} else {
			*pa = (vm_paddr_t)xstart;
			*len = (vm_size_t)count;
		}
	}
	bus_topo_unlock();
	return (error);
}

static enum pb_rule
pb_rule_state(void)
{
	uint8_t active = 0;
	size_t len = sizeof(active);
	char name[] = PB_ACTIVE_SYSCTL;

	if (kernel_sysctlbyname(curthread, name, &active, &len, NULL, 0,
	    NULL, 0) != 0)
		return (PB_RULE_ABSENT);
	return (active != 0 ? PB_RULE_ON : PB_RULE_OFF);
}

static uint64_t
pb_fixups(void)
{
	uint64_t v = 0;
	size_t len = sizeof(v);
	char name[] = PB_FIXUPS_SYSCTL;

	if (kernel_sysctlbyname(curthread, name, &v, &len, NULL, 0, NULL,
	    0) != 0)
		return (0);
	return (v);
}

/*
 * Eight-byte loads at an address that is not eight-byte aligned.  On a
 * mapping where the kernel emulates the access this is the cost of the
 * emulation; on a mapping that allows it, the cost of the load.
 */
static uint64_t
pb_unaligned(const struct pb_map *m, u_int loads)
{
	uint64_t s = 0;
	size_t room = (m->size - PB_UNALIGNED_OFFSET - STREAM_LOAD_BYTES) /
	    STREAM_LOAD_BYTES;
	size_t i = 0;

	for (u_int n = 0; n < loads; n++) {
		const volatile uint64_t *p = (const volatile uint64_t *)
		    ((uintptr_t)m->base + PB_UNALIGNED_OFFSET +
		    i * STREAM_LOAD_BYTES);

		s += *p;
		i = (i + 1) % room;
	}
	return (s);
}

/* The stream and memcpy() rates of one mapping. */
static void
pb_read_mapping(const struct pb_map *m, void *ram, uint64_t *stream_kibps,
    uint64_t *memcpy_kibps)
{
	uint64_t t0, t1;

	/* The loads are not dropped by the compiler; the sum is not kept. */
	t0 = pb_now_ns();
	(void)stream_sum((const volatile uint64_t *)(uintptr_t)m->base,
	    m->size / STREAM_LOAD_BYTES);
	t1 = pb_now_ns();
	*stream_kibps = pb_kibps(m->size, t1 - t0);
	t0 = pb_now_ns();
	memcpy(ram, m->base, m->size);
	t1 = pb_now_ns();
	*memcpy_kibps = pb_kibps(m->size, t1 - t0);
}

/* The time of mapping and unmapping the BAR, in picoseconds per pair. */
static uint64_t
pb_map_cost(vm_paddr_t pa, vm_size_t size, vm_memattr_t attr, u_int loops)
{
	uint64_t t0, t1;

	if (loops == 0)
		return (0);
	t0 = pb_now_ns();
	for (u_int i = 0; i < loops; i++) {
		void *va = pmap_mapdev_attr(pa, size, attr);

		if (va == NULL)
			return (0);
		pmap_unmapdev(va, size);
	}
	t1 = pb_now_ns();
	return ((t1 - t0) * PB_PS_PER_NS / loops);
}

/* The control: the same memcpy() between two buffers of RAM. */
static void
pb_ram_control(void *ram, vm_size_t size)
{
	void *ram2 = malloc(size, M_PCIEBENCH, M_WAITOK | M_ZERO);
	uint64_t t0, t1;

	t0 = pb_now_ns();
	memcpy(ram2, ram, size);
	t1 = pb_now_ns();
	pb.ram_memcpy_kibps = pb_kibps(size, t1 - t0);
	free(ram2, M_PCIEBENCH);
}

/* One run; the lock is held. */
int
pb_run(void)
{
	vm_paddr_t pa;
	vm_size_t barlen, size;
	struct pb_map wc, uc;
	uint64_t t0, t1, fix0;
	void *ram;
	int error;

	error = pb_find_bar(&pa, &barlen);
	if (error != 0)
		return (error);
	size = rounddown2(MIN((vm_size_t)pb.span, barlen), PAGE_SIZE);
	if (size < PAGE_SIZE) {
		pb_fail("refused: the BAR is smaller than a page");
		return (EINVAL);
	}
	pb.bar_length = barlen;
	pb.rule = pb_rule_state();
	ram = malloc(size, M_PCIEBENCH, M_WAITOK | M_ZERO);

	pb_ram_control(ram, size);

	wc.size = uc.size = size;
	wc.base = pmap_mapdev_attr(pa, size, VM_MEMATTR_WRITE_COMBINING);
	uc.base = pmap_mapdev_attr(pa, size, VM_MEMATTR_UNCACHEABLE);
	if (wc.base == NULL || uc.base == NULL) {
		if (wc.base != NULL)
			pmap_unmapdev(wc.base, size);
		if (uc.base != NULL)
			pmap_unmapdev(uc.base, size);
		free(ram, M_PCIEBENCH);
		pb_fail("error: the BAR could not be mapped");
		return (ENOMEM);
	}
	pb_read_mapping(&wc, ram, &pb.wc_stream_kibps, &pb.wc_memcpy_kibps);
	pb_read_mapping(&uc, ram, &pb.uc_stream_kibps, &pb.uc_memcpy_kibps);

	pb.wc_unaligned_ps = pb.wc_unaligned_fixups = 0;
	if (pb.unaligned_loads != 0) {
		fix0 = pb_fixups();
		t0 = pb_now_ns();
		(void)pb_unaligned(&wc, pb.unaligned_loads);
		t1 = pb_now_ns();
		pb.wc_unaligned_fixups = pb_fixups() - fix0;
		pb.wc_unaligned_ps = (t1 - t0) * PB_PS_PER_NS /
		    pb.unaligned_loads;
	}
	pmap_unmapdev(wc.base, size);
	pmap_unmapdev(uc.base, size);
	free(ram, M_PCIEBENCH);

	pb.wc_map_ps = pb_map_cost(pa, size, VM_MEMATTR_WRITE_COMBINING,
	    pb.map_loops);
	pb.uc_map_ps = pb_map_cost(pa, size, VM_MEMATTR_UNCACHEABLE,
	    pb.map_loops);
	pb.runs_done++;
	strlcpy(pb.status, "ok", sizeof(pb.status));
	return (0);
}

