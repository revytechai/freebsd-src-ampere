/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The rows of the paths that change a mapping after it was made: mprotect()
 * adding and removing write, mlock(), the count of superpages, the kernel
 * reading into a window that cannot be written, and a request on a device node
 * that was opened read-only.  The invariant behind them is that no mapping that
 * can write is of Normal memory; the rows show what a program sees, and the
 * comparison of two kernels says whether it is the same.
 */

#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/pciio.h>
#include <sys/param.h>

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#include "compat_internal.h"
#include "shared/seriesnames.h"
#include "shared/sysnum.h"

#define	NOT_RUN_DETAIL	"stores are made only into a BAR that --allow-write " \
			"names, through a mapping the kernel gave a Device " \
			"attribute"
/* The counters of superpages the kernel keeps, by architecture. */
static const char *const promotion_sysctls[] = {
	"vm.pmap.l2.promotions",
	"vm.pmap.pde.promotions",
};

static void
add_probe(struct compat_ctx *c, const char *id, struct compat_probe p,
    enum compat_class cls)
{

	compat_add(c->bar, id, p.outcome, 0, cls, p.memtype, NULL);
}

static void
add_not_run(struct compat_ctx *c, const char *id)
{

	compat_add(c->bar, id, COMPAT_NOT_RUN, 0, COMPAT_CLASS_SAME,
	    COMPAT_MEMTYPE_NONE, NOT_RUN_DETAIL);
}

/* A mapping that can write, made read-only before it was touched, then writable. */
static void
mprotect_adds_write(struct compat_ctx *c)
{
	struct compat_view v;

	compat_map(c, MAP_ACCESS_READ_WRITE, VM_MEMATTR_WRITE_COMBINING, 0,
	    NULL, &v);
	if (v.base == NULL)
		return;
	if (mprotect((void *)v.win, c->span, PROT_READ) != 0) {
		compat_add(c->bar, "mprotect.add.read_only", COMPAT_ERRNO,
		    errno, COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
		compat_unmap(&v);
		return;
	}
	add_probe(c, "mprotect.add.ro_unaligned",
	    compat_do(c, &v, ACCESS_LOAD_UNALIGNED_8), COMPAT_CLASS_SAME);
	if (mprotect((void *)v.win, c->span, PROT_READ | PROT_WRITE) != 0) {
		compat_add(c->bar, "mprotect.add.write", COMPAT_ERRNO, errno,
		    COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
		compat_unmap(&v);
		return;
	}
	if (compat_may_store(c, &v)) {
		add_probe(c, "mprotect.add.store",
		    compat_do(c, &v, ACCESS_STORE_ALIGNED), COMPAT_CLASS_SAME);
		add_probe(c, "mprotect.add.rw_unaligned",
		    compat_do(c, &v, ACCESS_LOAD_UNALIGNED_8),
		    COMPAT_CLASS_UNTIL_EL0_FIXUP);
	} else {
		add_not_run(c, "mprotect.add.store");
		add_not_run(c, "mprotect.add.rw_unaligned");
	}
	compat_unmap(&v);
}

/* A mapping that can write, touched, then made read-only: the page stays. */
static void
mprotect_removes_write(struct compat_ctx *c)
{
	struct compat_view v;

	compat_map(c, MAP_ACCESS_READ_WRITE, VM_MEMATTR_WRITE_COMBINING, 0,
	    NULL, &v);
	if (v.base == NULL)
		return;
	(void)compat_do(c, &v, ACCESS_LOAD_ALIGNED);
	if (mprotect((void *)v.win, c->span, PROT_READ) != 0) {
		compat_add(c->bar, "mprotect.remove.read_only", COMPAT_ERRNO,
		    errno, COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
		compat_unmap(&v);
		return;
	}
	add_probe(c, "mprotect.remove.unaligned",
	    compat_do(c, &v, ACCESS_LOAD_UNALIGNED_8),
	    COMPAT_CLASS_UNTIL_EL0_FIXUP);
	if (compat_may_store(c, &v))
		add_probe(c, "mprotect.remove.store",
		    compat_do(c, &v, ACCESS_STORE_ONE), COMPAT_CLASS_SAME);
	else
		add_not_run(c, "mprotect.remove.store");
	compat_unmap(&v);
}

/* The unaligned load before, during and after the pages are locked. */
static void
mlock_row(struct compat_ctx *c)
{
	struct compat_view v;
	struct compat_probe before, locked, after;
	int err = 0;

	compat_map(c, MAP_ACCESS_READ_ONLY, VM_MEMATTR_WRITE_COMBINING, 0,
	    NULL, &v);
	if (v.base == NULL)
		return;
	before = compat_do(c, &v, ACCESS_LOAD_UNALIGNED_8);
	if (mlock((void *)v.win, COMPAT_PAGE_BYTES) != 0)
		err = errno;
	locked = compat_do(c, &v, ACCESS_LOAD_UNALIGNED_8);
	if (err == 0)
		munlock((void *)v.win, COMPAT_PAGE_BYTES);
	after = compat_do(c, &v, ACCESS_LOAD_UNALIGNED_8);
	if (err != 0)
		compat_add(c->bar, "mlock.attribute", COMPAT_ERRNO, err,
		    COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
	else
		compat_add(c->bar, "mlock.attribute", before.outcome ==
		    locked.outcome && locked.outcome == after.outcome ?
		    COMPAT_UNCHANGED : COMPAT_CHANGED, 0, COMPAT_CLASS_SAME,
		    COMPAT_MEMTYPE_NONE, NULL);
	compat_unmap(&v);
}

/* The counter of superpages the kernel keeps, if it has one. */
static bool
promotions(uint64_t *out)
{
	uint64_t raw = 0;
	size_t len;

	for (size_t i = 0; i < nitems(promotion_sysctls); i++) {
		len = sizeof(raw);
		if (sysctlbyname(promotion_sysctls[i], &raw, &len, NULL, 0) == 0)
			return (sysctl_number(&raw, len, out));
	}
	return (false);
}

/* A superpage of window pages: touched page by page, none may be promoted. */
static void
promotion_row(struct compat_ctx *c)
{
	struct compat_view v;
	uint64_t before, after;
	const volatile unsigned char *p;
	unsigned char sink = 0;

	if (!promotions(&before)) {
		compat_add(c->bar, "promotion.window", COMPAT_UNSUPPORTED, 0,
		    COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
		return;
	}
	compat_map(c, MAP_ACCESS_READ_ONLY, VM_MEMATTR_WRITE_COMBINING, 0,
	    NULL, &v);
	if (v.base == NULL)
		return;
	p = (const volatile unsigned char *)v.win;
	for (uint64_t off = 0; off < c->span; off += COMPAT_PAGE_BYTES)
		sink ^= p[off];
	(void)sink;
	compat_add(c->bar, "promotion.window", promotions(&after) &&
	    after > before ? COMPAT_PROMOTED : COMPAT_NONE, 0,
	    COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
	compat_unmap(&v);
}

/* The kernel is asked to write into a window that cannot be written. */
static void
read_into_row(struct compat_ctx *c)
{
	struct compat_view v;
	int err;

	compat_map(c, MAP_ACCESS_READ_ONLY, VM_MEMATTR_WRITE_COMBINING, 0,
	    NULL, &v);
	if (v.base == NULL)
		return;
	/* /dev/zero would zero the window if the kernel let it: only if allowed. */
	if (!compat_may_probe_store(c, &v)) {
		add_not_run(c, "kernel.read_into_readonly");
		compat_unmap(&v);
		return;
	}
	err = compat_read_into(v.win, sizeof(uint64_t));
	if (err == EFAULT)
		compat_add(c->bar, "kernel.read_into_readonly", COMPAT_EFAULT,
		    0, COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
	else
		compat_add(c->bar, "kernel.read_into_readonly", err == 0 ?
		    COMPAT_OK : COMPAT_ERRNO, err, COMPAT_CLASS_SAME,
		    COMPAT_MEMTYPE_NONE, NULL);
	compat_unmap(&v);
}

/* The request on a device node that was opened for reading only. */
static void
open_readonly_row(struct compat_ctx *c)
{
	struct pci_bar_mmap pbm = { .pbm_sel = c->t->sel, .pbm_reg = c->t->reg,
	    .pbm_memattr = VM_MEMATTR_WRITE_COMBINING };
	int fd = open(PCI_DEVICE_NODE, O_RDONLY);

	if (fd < 0) {
		compat_add(c->bar, "devpci.open_readonly.map", COMPAT_ERRNO,
		    errno, COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
		return;
	}
	if (ioctl(fd, PCIOCBARMMAP, &pbm) == 0) {
		munmap(pbm.pbm_map_base, pbm.pbm_map_length);
		compat_add(c->bar, "devpci.open_readonly.map", COMPAT_OK, 0,
		    COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
	} else {
		compat_add(c->bar, "devpci.open_readonly.map", COMPAT_ERRNO,
		    errno, COMPAT_CLASS_SAME, COMPAT_MEMTYPE_NONE, NULL);
	}
	close(fd);
}

void
compat_rows_protect(struct compat_ctx *c)
{

	mprotect_adds_write(c);
	mprotect_removes_write(c);
	mlock_row(c);
	promotion_row(c);
	read_into_row(c);
	open_readonly_row(c);
}
