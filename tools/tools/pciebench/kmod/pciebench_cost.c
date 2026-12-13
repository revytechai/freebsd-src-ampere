/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The cost measures of the probe that are not passes over a window: the unaligned
 * load loop, the map and unmap loop, and the control copy between two buffers of
 * RAM.  Only reads of a window; nothing here stores to one.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/malloc.h>
#include <sys/proc.h>
#include <sys/signalvar.h>
#include <sys/time.h>

#include <vm/vm.h>
#include <vm/pmap.h>

#include "pciebench_kmod.h"
#include "stream.h"

uint64_t
pb_now_ns(void)
{
	struct timespec ts;

	nanouptime(&ts);
	return ((uint64_t)ts.tv_sec * UNIT_NS_PER_SEC + (uint64_t)ts.tv_nsec);
}

/* A rate, in KiB per second, of bytes moved in a time; 0 for no time. */
uint64_t
pb_kibps(uint64_t bytes, uint64_t ns)
{

	if (ns == 0)
		return (0);
	return (bytes / UNIT_BYTES_PER_KIB * UNIT_NS_PER_SEC / ns);
}

/*
 * Is a misaligned access to a window served?  Where the hardware serves it
 * (not arm64) yes; on arm64 only where the kernel has the fixup, which its
 * counter says.  Said again in misaligned_ok.
 */
enum align_fixup
pb_fixup_state(void)
{
	enum align_fixup state;

	(void)pb_fixups();
#ifdef __aarch64__
	state = align_state(0, pb.fixups_present);
#else
	state = align_state(1, pb.fixups_present);
#endif
	pb.misaligned_ok = state == ALIGN_FIXUP_PRESENT;
	return (state);
}

/*
 * Eight-byte loads at an address that is not eight-byte aligned.  On a
 * mapping where the kernel emulates the access this is the cost of the
 * emulation; on a mapping that allows it, the cost of the load.
 */
uint64_t
pb_unaligned(const void *base, vm_size_t size, u_int loads)
{
	uint64_t s = 0;
	size_t room = (size - PB_UNALIGNED_OFFSET - STREAM_LOAD_BYTES) /
	    STREAM_LOAD_BYTES;
	size_t i = 0;

	for (u_int n = 0; n < loads; n++) {
		const volatile uint64_t *p = (const volatile uint64_t *)
		    ((uintptr_t)base + PB_UNALIGNED_OFFSET +
		    i * STREAM_LOAD_BYTES);

		s += *p;
		i = (i + 1) % room;
	}
	return (s);
}

/*
 * The time of mapping and unmapping the BAR, in picoseconds per pair; 0 when
 * there are no loops.  A signal ends the loops: the error is the signal's.
 */
uint64_t
pb_map_cost(vm_paddr_t pa, vm_size_t size, vm_memattr_t attr, u_int loops,
    int *error)
{
	uint64_t t0, t1;
	u_int done;

	if (loops == 0)
		return (0);
	t0 = pb_now_ns();
	for (done = 0; done < loops; done++) {
		void *va;

		if (done % PB_SIGNAL_CHECK_EVERY == 0 &&
		    (*error = sig_intr()) != 0)
			break;
		va = pmap_mapdev_attr(pa, size, attr);
		if (va == NULL) {
			*error = ENOMEM;
			break;
		}
		pmap_unmapdev(va, size);
	}
	t1 = pb_now_ns();
	if (done == 0)
		return (0);
	return ((t1 - t0) * UNIT_PS_PER_NS / done);
}

/* The control: the same memcpy() between two buffers of RAM. */
void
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

