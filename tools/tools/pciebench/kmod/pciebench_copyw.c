/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The copies into a window and the fill of a window, timed, in the shapes that
 * a driver makes them: a page at window offsets 0, 1 and 15 from a buffer of RAM
 * at offsets 0 and 8, and a page of zeros at the same window offsets.  This is
 * the second file of the module that stores into a window, with the same gate
 * as the first: it is called once, from pb_write_run(), after that function has
 * returned unless allow_write is on, with a Device mapping that it made itself.
 * The copy is the kernel's: the framework copy where the kernel has one,
 * memcpy() and memset() where it does not.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/malloc.h>
#include <sys/time.h>

#include <vm/vm.h>

#include "pciebench_kmod.h"
#include "copyshape.h"

#if __has_include(<dev/pci/pcie_window_copy.h>)
#include <dev/pci/pcie_window_copy.h>
#define	PB_COPYW_FRAMEWORK	1
#endif

static const unsigned int pb_to_window_offset[] = {
	COPY_WINDOW_OFFSET_0, COPY_WINDOW_OFFSET_1, COPY_WINDOW_OFFSET_15,
};
static const unsigned int pb_to_ram_offset[] = {
	COPY_RAM_OFFSET_0, COPY_RAM_OFFSET_8,
};

static uint64_t
pb_copyw_now_ns(void)
{
	struct timespec ts;

	nanouptime(&ts);
	return ((uint64_t)ts.tv_sec * UNIT_NS_PER_SEC + (uint64_t)ts.tv_nsec);
}

static uint64_t
pb_copyw_rate(uint64_t bytes, uint64_t ns)
{

	return (ns == 0 ? 0 : bytes / UNIT_BYTES_PER_KIB * UNIT_NS_PER_SEC / ns);
}

/* The copies of a page into the window, by class of alignment. */
static void
pb_copyw_to(char *window, const char *ram, struct pb_copy_rates *r)
{
	uint64_t bytes[PB_COPY_CLASSES] = { 0 }, ns[PB_COPY_CLASSES] = { 0 };
	uint64_t t0, fix0;
	unsigned int cls;
	enum align_fixup fixup = pb_fixup_state();

	for (size_t w = 0; w < nitems(pb_to_window_offset); w++) {
		for (size_t m = 0; m < nitems(pb_to_ram_offset); m++) {
			if (!align_copy_allowed(fixup, pb_to_window_offset[w],
			    pb_to_ram_offset[m]))
				continue;
			cls = copy_ends_match(pb_to_window_offset[w],
			    pb_to_ram_offset[m]) ? PB_COPY_MATCHED :
			    PB_COPY_MISMATCHED;
			fix0 = pb_fixups();
			t0 = pb_copyw_now_ns();
#ifdef PB_COPYW_FRAMEWORK
			pcie_window_copy_to(window + pb_to_window_offset[w],
			    ram + pb_to_ram_offset[m], COPY_BYTES);
#else
			memcpy(window + pb_to_window_offset[w],
			    ram + pb_to_ram_offset[m], COPY_BYTES);
#endif
			ns[cls] += pb_copyw_now_ns() - t0;
			bytes[cls] += COPY_BYTES;
			r->fixups[cls] += pb_fixups() - fix0;
		}
	}
	for (cls = 0; cls < PB_COPY_CLASSES; cls++)
		r->kibps[cls] = pb_copyw_rate(bytes[cls], ns[cls]);
}

/* The fills of a page of zeros at the window offsets. */
static void
pb_copyw_set(char *window, struct pb_copy_rates *r)
{
	uint64_t bytes[PB_COPY_CLASSES] = { 0 }, ns[PB_COPY_CLASSES] = { 0 };
	uint64_t t0, fix0;
	unsigned int cls;
	enum align_fixup fixup = pb_fixup_state();

	for (size_t w = 0; w < nitems(pb_to_window_offset); w++) {
		if (!align_copy_allowed(fixup, pb_to_window_offset[w],
		    COPY_RAM_OFFSET_0))
			continue;
		cls = copy_ends_match(pb_to_window_offset[w], COPY_RAM_OFFSET_0) ?
		    PB_COPY_MATCHED : PB_COPY_MISMATCHED;
		fix0 = pb_fixups();
		t0 = pb_copyw_now_ns();
#ifdef PB_COPYW_FRAMEWORK
		pcie_window_set(window + pb_to_window_offset[w], 0, COPY_BYTES);
#else
		memset(window + pb_to_window_offset[w], 0, COPY_BYTES);
#endif
		ns[cls] += pb_copyw_now_ns() - t0;
		bytes[cls] += COPY_BYTES;
		r->fixups[cls] += pb_fixups() - fix0;
	}
	for (cls = 0; cls < PB_COPY_CLASSES; cls++)
		r->kibps[cls] = pb_copyw_rate(bytes[cls], ns[cls]);
}

void
pb_copyw_run(void *window, vm_size_t size)
{
	struct pb_copy_rates to = { .kibps = { 0 } }, set = { .kibps = { 0 } };
	char *ram;

	if (size < COPY_BYTES + COPY_ALIGN)
		return;
	ram = malloc(COPY_BYTES + COPY_ALIGN, M_PCIEBENCH, M_WAITOK | M_ZERO);
	pb_copyw_to(window, ram, &to);
	pb_copyw_set(window, &set);
	free(ram, M_PCIEBENCH);
	pb.copy_toio_kibps[PB_COPY_MATCHED] = to.kibps[PB_COPY_MATCHED];
	pb.copy_toio_kibps[PB_COPY_MISMATCHED] = to.kibps[PB_COPY_MISMATCHED];
	pb.copy_memset_kibps[PB_COPY_MATCHED] = set.kibps[PB_COPY_MATCHED];
	pb.copy_memset_kibps[PB_COPY_MISMATCHED] = set.kibps[PB_COPY_MISMATCHED];
	for (unsigned int c = 0; c < PB_COPY_CLASSES; c++)
		pb.copy_fixups[c] += to.fixups[c] + set.fixups[c];
}
