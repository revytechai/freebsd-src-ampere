/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The copies a program makes into a window with the C library: memcpy() of one
 * page at an aligned offset and at offset one, and memset() of one page.  Their
 * heads and tails are unaligned stores and memset() of zeros is a cache-line
 * zeroing instruction, which a Device mapping refuses: today each of the
 * unaligned shapes records a fault with its address, and with a kernel that
 * serves the access it records a rate.  Only under --allow-write, only into the
 * last window of the BAR that was named, and only through a mapping that can
 * write and that the kernel gave a Device attribute (a store through a Normal
 * one is the case of the erratum and is never made).
 */

#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/pciio.h>

#include <sys/param.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pciebench.h"
#include "shared/copyshape.h"
#include "shared/seriesnames.h"
#include "shared/sysnum.h"
#include "shared/writepat.h"

/* Copies of one shape in a timed pass: enough to time, few enough to be brief. */
#define	COPY_REPS		256
#define	COPY_MEMSET_BYTE	0xa5
/* The fill that makes DC ZVA the instruction of memset(): zero. */
#define	COPY_FILL_ZERO		0

/* The shapes need a page and a byte past it, and room to spare. */
#define	COPY_SPAN_MIN		(2 * COPY_BYTES)
#define	COPY_NOT_RUN		"not run: Normal-attribute stores are the " \
				"erratum case; this kernel gives the mapping a " \
				"Normal attribute"

enum copy_op {
	COPY_OP_MEMCPY_ALIGNED,
	COPY_OP_MEMCPY_OFFSET1,
	COPY_OP_MEMSET,
	COPY_OP_COUNT,			/* keep last */
};

static const char *const copy_op_id[COPY_OP_COUNT] = {
	[COPY_OP_MEMCPY_ALIGNED] = "libc_memcpy_aligned_kibps",
	[COPY_OP_MEMCPY_OFFSET1] = "libc_memcpy_offset1_kibps",
	[COPY_OP_MEMSET] = "libc_memset_kibps",
};
#define	COPY_FIXUPS_ID		"libc_copy_fixups_user"
#define	COPY_FIXUPS_SUFFIX	"align_fixups_user"

struct copy_job {
	enum copy_op	op;
	unsigned char	*window;	/* the first byte of the shape's window */
	const unsigned char *ram;
};

static void
copy_do(void *arg)
{
	struct copy_job *j = arg;

	for (int i = 0; i < COPY_REPS; i++) {
		switch (j->op) {
		case COPY_OP_MEMCPY_ALIGNED:
			memcpy(j->window, j->ram, COPY_BYTES);
			break;
		case COPY_OP_MEMCPY_OFFSET1:
			memcpy(j->window + COPY_WINDOW_OFFSET_1, j->ram,
			    COPY_BYTES + COPY_WINDOW_OFFSET_1);
			break;
		default:
			memset(j->window, COPY_FILL_ZERO, COPY_BYTES);
			break;
		}
	}
}

/* The count of accesses the kernel served at EL0, or false if it has none. */
static bool
copy_fixups_user(uint64_t *out)
{
	char name[SYSCTL_NAME_MAX];
	uint64_t raw = 0;
	size_t len;

	for (size_t which = 0; which < SERIES_PREFIXES; which++) {
		if (!series_name(name, sizeof(name), which,
		    COPY_FIXUPS_SUFFIX))
			continue;
		len = sizeof(raw);
		if (sysctlbyname(name, &raw, &len, NULL, 0) == 0)
			return (sysctl_number(&raw, len, out));
	}
	return (false);
}

static void
copy_mark(struct bench *b, const char *selstr, int reg, const char *tag,
    enum unavailable_code code, const char *why)
{
	char id[MEASURE_ID_MAX];

	for (int op = 0; op < COPY_OP_COUNT; op++) {
		bar_measure_id(id, sizeof(id), selstr, reg, tag,
		    copy_op_id[op]);
		bench_unavailable(b, id, "libc copy into the window", code,
		    why);
	}
}

void
bar_copy_mark(struct bench *b, const char *selstr, int reg,
    enum unavailable_code code, const char *why)
{

	copy_mark(b, selstr, reg, COPY_TAG, code, why);
}

/* One shape, timed; recorded only when the whole pass went through. */
static void
copy_shape(struct bench *b, const char *selstr, int reg, enum copy_op op,
    unsigned char *window, const unsigned char *ram)
{
	struct copy_job j = { .op = op, .window = window, .ram = ram };
	char id[MEASURE_ID_MAX], why[REASON_MAX];
	uintptr_t addr = 0;
	uint64_t t0, t1;

	bar_measure_id(id, sizeof(id), selstr, reg, COPY_TAG, copy_op_id[op]);
	t0 = now_ns();
	if (!write_guarded(copy_do, &j, &addr)) {
		snprintf(why, sizeof(why), "the copy faulted at address %#jx "
		    "(an access that a Device mapping does not serve)",
		    (uintmax_t)addr);
		bench_unavailable(b, id, "libc copy into the window",
		    UNAVAILABLE_FAULTED, why);
		return;
	}
	t1 = now_ns();
	bench_add_rate(b, id, "libc copy into the window", "KiB/s", ROLE_PROBE,
	    (double)COPY_BYTES * COPY_REPS / UNIT_BYTES_PER_KIB, t0, t1);
}

void
bar_copy_run(struct bench *b, int fd, const struct devinfo *di,
    const struct bar *bar, uint64_t span, const char *selstr)
{
	struct pci_bar_mmap pbm;
	char why[REASON_MAX];
	unsigned char *ram, *window;
	uint64_t fix0 = 0, fix1 = 0;
	bool have_fixups;

	if (bar_mmap(fd, &di->sel, bar->reg, bar_access_flags(
	    MAP_ACCESS_READ_WRITE), bar_attr_value(0), &pbm) != 0) {
		snprintf(why, sizeof(why), "PCIOCBARMMAP (read-write): %s; "
		    "nothing was copied", strerror(errno));
		copy_mark(b, selstr, bar->reg, COPY_TAG,
		    UNAVAILABLE_MAP_REFUSED, why);
		return;
	}
	if (!bar_attr_is_device(pbm.pbm_memattr) ||
	    pbm.pbm_bar_off + write_window_offset(bar->length, span) + span >
	    pbm.pbm_map_length || span < COPY_SPAN_MIN) {
		copy_mark(b, selstr, bar->reg, COPY_TAG,
		    UNAVAILABLE_NOT_WRITABLE, COPY_NOT_RUN);
		munmap(pbm.pbm_map_base, pbm.pbm_map_length);
		return;
	}
	ram = malloc(COPY_BYTES + COPY_WINDOW_OFFSET_1);
	if (ram == NULL) {
		copy_mark(b, selstr, bar->reg, COPY_TAG, UNAVAILABLE_ERROR,
		    "no memory for the source buffer");
		munmap(pbm.pbm_map_base, pbm.pbm_map_length);
		return;
	}
	memset(ram, COPY_MEMSET_BYTE, COPY_BYTES + COPY_WINDOW_OFFSET_1);
	window = (unsigned char *)pbm.pbm_map_base + pbm.pbm_bar_off +
	    write_window_offset(bar->length, span);
	have_fixups = copy_fixups_user(&fix0);
	for (int op = 0; op < COPY_OP_COUNT; op++)
		copy_shape(b, selstr, bar->reg, (enum copy_op)op, window, ram);
	if (have_fixups && copy_fixups_user(&fix1)) {
		char id[MEASURE_ID_MAX];

		bar_measure_id(id, sizeof(id), selstr, bar->reg, COPY_TAG,
		    COPY_FIXUPS_ID);
		bench_add(b, id, "Accesses served at EL0 during the copies",
		    "count", ROLE_PROBE, DIR_LOWER_IS_BETTER,
		    (double)(fix1 - fix0));
	}
	free(ram);
	munmap(pbm.pbm_map_base, pbm.pbm_map_length);
}
