/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * A BAR that is shared memory, for the tests that map it: the test brings its own
 * ioctl(), which answers PCIOCBARMMAP with a mapping of that memory, so that no
 * device is touched.  A test says what each request gets through fb_hook (the
 * memory, the protection, the attribute reported, an errno to refuse with, a range
 * to make read-only afterwards); without a hook every mapping is the BAR itself,
 * writable only if it asked to be, and reported as the attribute in fb_attr.
 */

#ifndef _PCIEBENCH_TESTS_FAKEBAR_H_
#define	_PCIEBENCH_TESTS_FAKEBAR_H_

#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/pciio.h>
#include <sys/param.h>

#include <dev/pci/pcireg.h>

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>

#include "check.h"
#include "testattr.h"
#include "../pciebench.h"

#define	FB_EXIT_SETUP	2
#define	FB_VENDOR	0x1002
/* The device of the tests, a display device at 0:13:1:0, and its one BAR. */
#define	FB_BUS		13
#define	FB_SLOT		1
#define	FB_REG		PCIR_BAR(1)

/* What a request is asked for. */
struct fb_ask {
	bool	rw;
	int	memattr;
};

/* What the test makes of it. */
struct fb_give {
	int	file;		/* the memory mapped */
	int	prot;
	int	memattr;	/* the attribute reported */
	int	err;		/* not 0: the request is refused with it */
	size_t	ro_off;		/* a range of the mapping made read-only after */
	size_t	ro_len;
	size_t	bar_length;	/* what the mapping says the BAR is */
	size_t	map_length;	/* what the mapping says its length is; 0: all */
};

static int fb_file;
static unsigned char *fb_ram;
static size_t fb_bytes;
static int fb_attr = FB_ATTR_DEVICE;
static void (*fb_hook)(const struct fb_ask *, struct fb_give *);
static int fb_rw_requests, fb_ro_requests;

bool
pci_cfg_read(int fd __unused, const struct pcisel *sel __unused, int reg,
    int width __unused, uint32_t *out)
{

	*out = (reg == PCIR_VENDOR) ? FB_VENDOR : (reg == PCIR_COMMAND) ?
	    PCIM_CMD_MEMEN : 0;
	return (true);
}

int
ioctl(int fd __unused, unsigned long req, ...)
{
	va_list ap;
	struct pci_bar_mmap *pbm;
	struct fb_ask ask;
	struct fb_give give;

	va_start(ap, req);
	pbm = va_arg(ap, struct pci_bar_mmap *);
	va_end(ap);
	if (req != PCIOCBARMMAP) {
		errno = ENOTTY;
		return (-1);
	}
	ask = (struct fb_ask){ .rw = (pbm->pbm_flags & PCIIO_BAR_MMAP_RW) != 0,
	    .memattr = pbm->pbm_memattr };
	/* The counters are up before the hook is asked: it sees this request. */
	if (ask.rw)
		fb_rw_requests++;
	else
		fb_ro_requests++;
	give = (struct fb_give){ .file = fb_file, .prot = PROT_READ |
	    (ask.rw ? PROT_WRITE : 0), .memattr = fb_attr,
	    .bar_length = fb_bytes };
	if (fb_hook != NULL)
		fb_hook(&ask, &give);
	if (give.err != 0) {
		errno = give.err;
		return (-1);
	}
	pbm->pbm_memattr = give.memattr;
	pbm->pbm_map_base = mmap((pbm->pbm_flags & PCIIO_BAR_MMAP_FIXED) != 0 ?
	    pbm->pbm_map_base : NULL, fb_bytes, give.prot, MAP_SHARED |
	    ((pbm->pbm_flags & PCIIO_BAR_MMAP_FIXED) != 0 ? MAP_FIXED : 0),
	    give.file, 0);
	if (pbm->pbm_map_base == MAP_FAILED)
		return (-1);
	if (give.ro_len != 0)
		mprotect((char *)pbm->pbm_map_base + give.ro_off, give.ro_len,
		    PROT_READ);
	pbm->pbm_map_length = give.map_length != 0 ? give.map_length : fb_bytes;
	pbm->pbm_bar_off = 0;
	pbm->pbm_bar_length = give.bar_length;
	return (0);
}

/* The memory of the BAR, and a second view of it for the test to look at. */
static bool __unused
fb_setup(size_t bytes)
{

	fb_bytes = bytes;
	fb_file = shm_open(SHM_ANON, O_RDWR, 0600);
	if (fb_file < 0 || ftruncate(fb_file, (off_t)bytes) != 0)
		return (false);
	fb_ram = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fb_file,
	    0);
	return (fb_ram != MAP_FAILED);
}

static const struct measure * __unused
fb_find(const struct bench *b, const char *id)
{

	for (size_t i = 0; i < b->nm; i++)
		if (strcmp(b->m[i].id, id) == 0)
			return (&b->m[i]);
	return (NULL);
}

/* Run the reads, and the write test if o names a BAR, on one display device. */
static void __unused
fb_run(struct bench *b, const char *allow, uint64_t span, size_t windows)
{
	struct devinfo d;
	struct options o = { .do_bar = true, .bar_span = span, .rand_loads = 16 };

	memset(&d, 0, sizeof(d));
	d.sel = (struct pcisel){ .pc_bus = FB_BUS, .pc_dev = FB_SLOT };
	d.class = PCIC_DISPLAY;
	d.display = true;
	d.nbar = 1;
	d.bar[0] = (struct bar){ .reg = FB_REG, .prefetchable = true,
	    .enabled = true, .length = span * windows };
	strlcpy(d.driver, "none", sizeof(d.driver));
	if (allow != NULL) {
		CHECK(write_target_parse(allow, &o.allow[0]));
		o.nallow = 1;
	}
	b->devs.dev = &d;
	b->devs.n = 1;
	bar_run(b, -1, &o);
	b->devs.dev = NULL;
	b->devs.n = 0;
}

#endif	/* _PCIEBENCH_TESTS_FAKEBAR_H_ */
