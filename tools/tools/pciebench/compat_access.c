/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The accesses of the compatibility suite, each made under the guard so that a
 * refusal is an outcome, and the mapping of a window.  This is the one file of
 * the suite that stores to a window: the stores are the ones of compat_do() for
 * the store kinds, and a row calls them only when compat_may_store() said yes
 * (the run was told to write to that BAR, and the kernel gave the mapping a
 * Device attribute).
 */

#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/pciio.h>
#include <sys/param.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>

#include "compat_internal.h"
#include "shared/copyshape.h"
#include "shared/seriesnames.h"
#include "shared/writepat.h"

/* The widths of the aligned accesses, in bytes, and the offsets they use. */
#define	WIDTH_1		1
#define	WIDTH_2		2
#define	WIDTH_4		4
#define	WIDTH_8		8
#define	WIDTH_16	16
#define	OFFSET_UNALIGNED	1
/* A pattern byte for the stores: something a window is unlikely to hold. */
#define	STORE_PATTERN	0x5a
#define	COUNTER_SUFFIX	"align_fixups_user"

struct access_job {
	enum compat_access	kind;
	uintptr_t		addr;
	bool			ok;	/* a store that was read back */
	uint64_t		sink;
};

static uint64_t
load_pair(uintptr_t a)
{
#ifdef __aarch64__
	uint64_t x0, x1;

	__asm__ __volatile__("ldp %0, %1, [%2]" : "=r" (x0), "=r" (x1) :
	    "r" (a) : "memory");
	return (x0 ^ x1);
#else
	return (*(const volatile uint64_t *)a ^
	    *(const volatile uint64_t *)(a + WIDTH_8));
#endif
}

static void
load_aligned(struct access_job *j)
{
	uintptr_t a = j->addr;

	j->sink += *(const volatile uint8_t *)a;
	j->sink += *(const volatile uint16_t *)(a + WIDTH_2);
	j->sink += *(const volatile uint32_t *)(a + WIDTH_4);
	j->sink += *(const volatile uint64_t *)(a + WIDTH_8);
	j->sink += (uint64_t)*(const volatile __uint128_t *)(a + WIDTH_16);
}

/* Stores of every width, each at its own aligned place, each read back. */
static void
store_aligned(struct access_job *j)
{
	uintptr_t a = j->addr;
	volatile uint8_t *p1 = (volatile uint8_t *)a;
	volatile uint16_t *p2 = (volatile uint16_t *)(a + WIDTH_2);
	volatile uint32_t *p4 = (volatile uint32_t *)(a + WIDTH_4);
	volatile uint64_t *p8 = (volatile uint64_t *)(a + WIDTH_8);
	volatile __uint128_t *p16 = (volatile __uint128_t *)(a + WIDTH_16);
	const __uint128_t v16 = ((__uint128_t)write_pattern(1, 1) <<
	    WRITE_HIGH_SHIFT) | write_pattern(2, 1);

	*p1 = STORE_PATTERN;
	*p2 = (uint16_t)write_pattern(0, 2);
	*p4 = (uint32_t)write_pattern(0, 4);
	*p8 = write_pattern(0, WIDTH_8);
	*p16 = v16;
	j->ok = *p1 == STORE_PATTERN && *p2 == (uint16_t)write_pattern(0, 2) &&
	    *p4 == (uint32_t)write_pattern(0, 4) &&
	    *p8 == write_pattern(0, WIDTH_8) && *p16 == v16;
}

static void
access_do(void *arg)
{
	struct access_job *j = arg;
	unsigned char ram[COPY_BYTES + OFFSET_UNALIGNED];
	unsigned char *w = (unsigned char *)j->addr;

	switch (j->kind) {
	case ACCESS_LOAD_ALIGNED:
		load_aligned(j);
		break;
	case ACCESS_LOAD_UNALIGNED_8:
		j->sink += *(const volatile uint64_t *)(j->addr +
		    OFFSET_UNALIGNED);
		break;
	case ACCESS_LOAD_UNALIGNED_PAIR:
		j->sink += load_pair(j->addr + OFFSET_UNALIGNED);
		break;
	case ACCESS_STORE_ALIGNED:
		store_aligned(j);
		break;
	case ACCESS_STORE_ONE:
		*(volatile uint64_t *)j->addr = write_pattern(0, WIDTH_8);
		break;
	case ACCESS_LIBC_MEMCPY_ALIGNED:
		memset(ram, STORE_PATTERN, sizeof(ram));
		memcpy(w, ram, COPY_BYTES);
		break;
	case ACCESS_LIBC_MEMCPY_OFFSET1:
		memset(ram, STORE_PATTERN, sizeof(ram));
		memcpy(w + OFFSET_UNALIGNED, ram, sizeof(ram));
		break;
	case ACCESS_LIBC_MEMSET:
		memset(w, 0, COPY_BYTES);
		break;
	}
}

/* The accesses the kernel served for programs so far, if it counts them. */
static bool
counter_read(uint64_t *out)
{

	return (series_sysctl_number(COUNTER_SUFFIX, out));
}

bool
compat_have_counter(void)
{
	uint64_t v;

	return (counter_read(&v));
}

enum compat_memtype
compat_memtype_from_counter(uint64_t before, uint64_t after, bool counted)
{

	if (!counted)
		return (COMPAT_MEMTYPE_NONE);
	if (after > before)
		return (COMPAT_MEMTYPE_DEVICE);
	if (after == before)
		return (COMPAT_MEMTYPE_NORMAL);
	/* The counter went backwards: it is not comparable across the read. */
	return (COMPAT_MEMTYPE_NONE);
}

static bool
is_load(enum compat_access kind)
{

	return (kind == ACCESS_LOAD_ALIGNED || kind == ACCESS_LOAD_UNALIGNED_8 ||
	    kind == ACCESS_LOAD_UNALIGNED_PAIR);
}

/* An unaligned load: the only access whose being served can say Normal. */
static bool
is_unaligned_load(enum compat_access kind)
{

	return (kind == ACCESS_LOAD_UNALIGNED_8 ||
	    kind == ACCESS_LOAD_UNALIGNED_PAIR);
}

struct compat_probe
compat_do_at(const struct compat_ctx *c, uintptr_t addr,
    enum compat_access kind)
{
	struct access_job j = { .kind = kind, .addr = addr };
	struct compat_probe r = { COMPAT_OK, COMPAT_MEMTYPE_NONE };
	uint64_t before = 0, after = 0;
	bool counted = c->counter && counter_read(&before);
	bool served = write_guarded(access_do, &j, NULL);

	if (served) {
		if (is_load(kind)) {
			r.outcome = COMPAT_SERVED;
			r.memtype = COMPAT_MEMTYPE_NONE;
			/*
			 * An unaligned load that is served says Normal only
			 * where the kernel counts the accesses it served for
			 * the program: a kernel that serves them without a
			 * counter may be serving a Device mapping too (the EL0
			 * fixup), so the row says nothing there.  An aligned
			 * load is served through every attribute, so it never
			 * says a memory type; only its fault does.
			 */
			if (is_unaligned_load(kind) && counted &&
			    counter_read(&after))
				r.memtype = compat_memtype_from_counter(before,
				    after, true);
		} else if (kind == ACCESS_STORE_ALIGNED && !j.ok) {
			r.outcome = COMPAT_CHANGED;	/* read back differently */
		}
		return (r);
	}
	r.outcome = guard_last_signal() == SIGBUS ? COMPAT_SIGBUS :
	    COMPAT_SIGSEGV;
	if (is_load(kind) && r.outcome == COMPAT_SIGBUS)
		r.memtype = COMPAT_MEMTYPE_DEVICE;
	return (r);
}

struct compat_probe
compat_do(const struct compat_ctx *c, const struct compat_view *v,
    enum compat_access kind)
{

	return (compat_do_at(c, v->win, kind));
}

int
compat_read_into(uintptr_t addr, size_t len)
{
	int fd = open("/dev/zero", O_RDONLY);
	int err = 0;

	if (fd < 0)
		return (errno);
	if (read(fd, (void *)addr, len) < 0)
		err = errno;
	close(fd);
	return (err);
}

void
compat_map(const struct compat_ctx *c, enum map_access access, int memattr,
    int extra_flags, void *at, struct compat_view *v)
{
	struct pci_bar_mmap pbm;
	int flags = bar_access_flags(access) | extra_flags;

	memset(v, 0, sizeof(*v));
	v->access = access;
	memset(&pbm, 0, sizeof(pbm));
	pbm.pbm_sel = c->t->sel;
	pbm.pbm_reg = c->t->reg;
	pbm.pbm_flags = flags;
	pbm.pbm_memattr = memattr;
	pbm.pbm_map_base = at;
	if (ioctl(c->fd, PCIOCBARMMAP, &pbm) != 0) {
		v->err = errno;
		return;
	}
	v->base = pbm.pbm_map_base;
	v->length = pbm.pbm_map_length;
	v->granted = pbm.pbm_memattr;
	v->win = (uintptr_t)pbm.pbm_map_base + (uintptr_t)pbm.pbm_bar_off +
	    (uintptr_t)c->win_off;
}

void
compat_unmap(struct compat_view *v)
{

	if (v->base != NULL)
		munmap(v->base, v->length);
	v->base = NULL;
}

bool
compat_may_store(const struct compat_ctx *c, const struct compat_view *v)
{

	return (c->t->may_write && v->base != NULL &&
	    v->access == MAP_ACCESS_READ_WRITE &&
	    bar_attr_is_device(v->granted));
}

bool
compat_may_probe_store(const struct compat_ctx *c, const struct compat_view *v)
{

	return (c->t->may_write && v->base != NULL &&
	    v->access == MAP_ACCESS_READ_ONLY &&
	    bar_attr_is_device(v->granted));
}
