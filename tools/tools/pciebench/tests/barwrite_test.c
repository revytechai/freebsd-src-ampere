/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The write test of a BAR: nothing is written without --allow-write for that
 * BAR; with it, only the last window is written, only through a read-write
 * mapping, and the readback counts nothing wrong on memory that holds what was
 * written.  The test brings its own ioctl(), which hands the tool a region of
 * shared memory as the BAR, so that no device is touched.
 */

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
#include "../shared/writepat.h"

#define	SPAN		8192
#define	WINDOWS		4
#define	BAR_BYTES	(SPAN * WINDOWS)
#define	LAST_WINDOW	(WINDOWS - 1)
#define	LOADS		16
#define	ATTRS		2
#define	WRITE_ATTRS	(ATTRS + 1)		/* Device, wc, uc */
#define	KINDS		2
/* The read-write row asks for one read-write mapping per run, and never stores. */
#define	RW_READ_ROW	1

/* After the stores of every attribute went through, the copies map the window once more. */
#define	COPY_ROW	1
/* The bytes at the start of the last window that the copies of the C library overwrite. */
#define	COPY_TOUCHED	4104
#define	PAGE		4096
#define	EXIT_TEST_SETUP	2

/* The device of the tests: a display device at 0:13:1:0 with one BAR. */
#define	DEV_DOMAIN	0
#define	DEV_BUS		13
#define	DEV_SLOT	1
#define	DEV_FUNC	0
#define	BAR_REG		PCIR_BAR(1)
#define	OTHER_REG	PCIR_BAR(2)
#define	OTHER_SLOT	2
#define	VENDOR_ID	0x1002

static int shm_fd;
static unsigned char *ram;	/* the test's own view of what the BAR is */
static int rw_prot;		/* the protection a read-write request gets */
static int rw_requests, ro_requests;
static bool late_fault;		/* the read-write window faults after its first page */
static bool short_map;		/* the mapping is smaller than the BAR */
static bool grant_device;	/* the kernel gives Device for every request */
static int normal_rw_requests;	/* read-write requests that got a Normal attribute */

bool
pci_cfg_read(int fd __unused, const struct pcisel *sel __unused, int reg,
    int width __unused, uint32_t *out)
{

	*out = (reg == PCIR_VENDOR) ? VENDOR_ID : (reg == PCIR_COMMAND) ?
	    PCIM_CMD_MEMEN : 0;
	return (true);
}

int
ioctl(int fd __unused, unsigned long req, ...)
{
	va_list ap;
	struct pci_bar_mmap *pbm;
	int prot = PROT_READ;

	va_start(ap, req);
	pbm = va_arg(ap, struct pci_bar_mmap *);
	va_end(ap);
	if (req != PCIOCBARMMAP) {
		errno = ENOTTY;
		return (-1);
	}
	if (grant_device)
		pbm->pbm_memattr = FB_ATTR_DEVICE;
	if ((pbm->pbm_flags & PCIIO_BAR_MMAP_RW) != 0) {
		rw_requests++;
		prot = rw_prot;
		/* A store through a Normal attribute is the case of the erratum:
		 * the window is handed out read-only, so that one would fault. */
		if (!bar_attr_is_device(pbm->pbm_memattr)) {
			normal_rw_requests++;
			prot = PROT_READ;
		}
	} else {
		ro_requests++;
	}
	pbm->pbm_map_base = mmap(NULL, BAR_BYTES, prot, MAP_SHARED, shm_fd, 0);
	if (pbm->pbm_map_base == MAP_FAILED)
		return (-1);
	pbm->pbm_map_length = BAR_BYTES;
	pbm->pbm_bar_off = 0;
	pbm->pbm_bar_length = short_map ? SPAN : BAR_BYTES;
	if (late_fault && (pbm->pbm_flags & PCIIO_BAR_MMAP_RW) != 0)
		mprotect((char *)pbm->pbm_map_base + LAST_WINDOW * SPAN + PAGE,
		    SPAN - PAGE, PROT_READ);
	return (0);
}

static void
reset(void)
{

	memset(ram, 0, BAR_BYTES);
	rw_prot = PROT_READ | PROT_WRITE;
	rw_requests = ro_requests = 0;
	late_fault = short_map = grant_device = false;
	normal_rw_requests = 0;
}

/*
 * The last window holds the pattern of the last pass beyond what the copies
 * wrote.  The seed of a pattern is new for every mapping, so it is read back
 * from the window: a word of the pattern is the position's term xor the seed,
 * so the word xor the term is the seed, and every word after the copies has the
 * same one.  It is never the fixed seed of the test.
 */
static bool
tail_holds_pattern(void)
{
	const uint64_t *w = (const uint64_t *)(const void *)(ram +
	    LAST_WINDOW * SPAN);
	uint64_t first = COPY_TOUCHED / WRITE_BYTES_8;
	uint64_t seed = w[first] ^ write_pattern(first, 0);

	if (seed == WRITE_PATTERN_SEED_16)
		return (false);
	for (uint64_t i = first; i < SPAN / WRITE_BYTES_8; i++)
		if (w[i] != write_pattern(i, seed))
			return (false);
	return (true);
}

static const struct measure *
find(const struct bench *b, const char *id)
{

	for (size_t i = 0; i < b->nm; i++)
		if (strcmp(b->m[i].id, id) == 0)
			return (&b->m[i]);
	return (NULL);
}

static size_t
count_with(const struct bench *b, const char *part)
{
	size_t n = 0;

	for (size_t i = 0; i < b->nm; i++)
		if (strstr(b->m[i].id, part) != NULL)
			n++;
	return (n);
}

static bool
all_zero(const unsigned char *p, size_t n)
{

	for (size_t i = 0; i < n; i++)
		if (p[i] != 0)
			return (false);
	return (true);
}

/* One display device with one prefetchable BAR of WINDOWS windows. */
static void
device(struct devinfo *d, const char *driver, int reg)
{

	memset(d, 0, sizeof(*d));
	d->sel = (struct pcisel){ .pc_domain = DEV_DOMAIN, .pc_bus = DEV_BUS,
	    .pc_dev = DEV_SLOT, .pc_func = DEV_FUNC };
	d->class = PCIC_DISPLAY;
	d->display = true;
	d->nbar = 1;
	d->bar[0] = (struct bar){ .reg = reg, .prefetchable = true,
	    .enabled = true, .length = BAR_BYTES };
	strlcpy(d->driver, driver, sizeof(d->driver));
}

static void
options(struct options *o, const char *allow)
{

	*o = (struct options){ .do_bar = true, .bar_span = SPAN,
	    .rand_loads = LOADS };
	if (allow != NULL) {
		CHECK(write_target_parse(allow, &o->allow[0]));
		o->nallow = 1;
	}
}

static void
run(struct bench *b, struct devinfo *d, const struct options *o)
{

	b->devs.dev = d;
	b->devs.n = 1;
	bar_run(b, -1, o);
	b->devs.dev = NULL;
	b->devs.n = 0;
}

/* Targets that do not allow a write to the BAR of the device of the tests. */
static const char *const other_targets[] = { NULL, "0:13:1:0:24",
    "0:13:2:0:20" };

static void
test_nothing_is_written_without_the_option(void)
{
	struct bench b;
	struct devinfo d;
	struct options o;

	/* No option at all, then an option for another BAR, then for another
	 * device: no read-write mapping is ever asked for. */
	device(&d, "none", BAR_REG);
	for (size_t i = 0; i < nitems(other_targets); i++) {
		reset();
		options(&o, other_targets[i]);
		bench_init(&b, 1);
		run(&b, &d, &o);
		CHECK(rw_requests == RW_READ_ROW);
		CHECK(ro_requests > 0);
		CHECK(count_with(&b, "write_") == 0);
		CHECK(all_zero(ram, BAR_BYTES));
		bench_free(&b);
	}
}

static void
test_only_the_last_window_is_written(void)
{
	static const char *const tag[WRITE_ATTRS] = { "dev", "wc", "uc" };
	static const char *const kind[KINDS] = { "write_bw_8", "write_bw_16" };
	struct bench b;
	struct devinfo d;
	struct options o;
	char id[MEASURE_ID_MAX];
	const struct measure *m;

	reset();
	grant_device = true;		/* a kernel where the series is active */
	device(&d, "vgapci", BAR_REG);
	options(&o, "0:13:1:0:20");
	bench_init(&b, 1);
	run(&b, &d, &o);
	CHECK(rw_requests == WRITE_ATTRS + RW_READ_ROW + COPY_ROW);
	CHECK(normal_rw_requests == 0);
	for (int a = 0; a < WRITE_ATTRS; a++) {
		for (int k = 0; k < KINDS; k++) {
			snprintf(id, sizeof(id), "bar.pci0:13:1:0.reg20.%s.%s",
			    tag[a], kind[k]);
			m = find(&b, id);
			CHECK(m != NULL);
			if (m != NULL) {
				CHECK(m->nvalues == 1);
				CHECK(m->direction == DIR_HIGHER_IS_BETTER);
				CHECK_STR(m->unit, "MiB/s");
			}
		}
		snprintf(id, sizeof(id), "bar.pci0:13:1:0.reg20.%s."
		    "write_readback_mismatches", tag[a]);
		m = find(&b, id);
		CHECK(m != NULL);
		if (m != NULL) {
			CHECK(m->nvalues == 1 && m->values[0] == 0);
			CHECK(m->direction == DIR_LOWER_IS_BETTER);
			CHECK_STR(m->unit, "count");
		}
	}
	/* The first windows are as they were; the last holds the pattern of
	 * the last pass (sixteen-byte stores). */
	CHECK(all_zero(ram, LAST_WINDOW * SPAN));
	CHECK(tail_holds_pattern());
	bench_free(&b);
}

/*
 * A kernel where the series is not active gives the write-combining and the
 * uncacheable request a Normal attribute.  Stores through it are the case of
 * the erratum: they must never be made, and the tool says so.  The window is
 * only written through the Device attribute it asks for itself.
 */
static void
test_a_normal_attribute_is_never_stored_through(void)
{
	struct bench b;
	struct devinfo d;
	struct options o;
	const struct measure *m;

	reset();
	device(&d, "none", BAR_REG);
	options(&o, "0:13:1:0:20");
	bench_init(&b, 1);
	run(&b, &d, &o);
	CHECK(rw_requests == WRITE_ATTRS + RW_READ_ROW + COPY_ROW);
	CHECK(normal_rw_requests == ATTRS + RW_READ_ROW + COPY_ROW);
	m = find(&b, "bar.pci0:13:1:0.reg20.dev.write_bw_16");
	CHECK(m != NULL && m->nvalues == 1);
	for (size_t i = 0; i < b.nm; i++) {
		/* No Normal-attribute store was tried: none faulted. */
		CHECK(b.m[i].unavailable != UNAVAILABLE_FAULTED);
		if (strstr(b.m[i].id, ".dev.") != NULL)
			continue;
		if (strstr(b.m[i].id, "write_") != NULL) {
			CHECK(b.m[i].unavailable == UNAVAILABLE_NOT_WRITABLE);
			CHECK(strstr(b.m[i].reason, "not run: Normal-attribute "
			    "stores are the erratum case") != NULL);
		}
	}
	/* The words written are the Device pass's: the 16-byte pattern. */
	CHECK(tail_holds_pattern());
	bench_free(&b);
}

static void
test_a_fault_is_a_result_and_stops_the_writes(void)
{
	struct bench b;
	struct devinfo d;
	struct options o;
	const struct measure *m;

	reset();
	rw_prot = PROT_READ;		/* the store faults */
	device(&d, "none", BAR_REG);
	options(&o, "0:13:1:0:20");
	bench_init(&b, ATTRS);
	run(&b, &d, &o);
	/* wc faulted at the probe; uc, and the next run, ask for nothing. */
	CHECK(rw_requests == RW_READ_ROW + 1);
	m = find(&b, "bar.pci0:13:1:0.reg20.dev.write_bw_8");
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_FAULTED);
	if (m != NULL)
		CHECK(strstr(m->reason, "faulted at address") != NULL);
	/* What ended the writes is said again, as it was: a fault. */
	m = find(&b, "bar.pci0:13:1:0.reg20.uc.write_bw_8");
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_FAULTED);
	if (m != NULL)
		CHECK(strstr(m->reason, "faulted at address") != NULL);
	b.run = 1;
	run(&b, &d, &o);
	CHECK(rw_requests == 2 * RW_READ_ROW + 1);
	CHECK(all_zero(ram, BAR_BYTES));
	bench_free(&b);
}

/* A fault after the probe page leaves no measure with a value and a fault. */
static void
test_a_fault_half_way_leaves_no_half_measure(void)
{
	struct bench b;
	struct devinfo d;
	struct options o;
	const struct measure *m;

	reset();
	late_fault = true;
	device(&d, "none", BAR_REG);
	options(&o, "0:13:1:0:20");
	bench_init(&b, 1);
	run(&b, &d, &o);
	CHECK(rw_requests == RW_READ_ROW + 1);
	CHECK(count_with(&b, "reg20.dev.write_bw_8") == 1);
	m = find(&b, "bar.pci0:13:1:0.reg20.dev.write_bw_8");
	CHECK(m != NULL && m->nvalues == 0 &&
	    m->unavailable == UNAVAILABLE_FAULTED);
	m = find(&b, "bar.pci0:13:1:0.reg20.dev.write_readback_mismatches");
	CHECK(m != NULL && m->nvalues == 0);
	bench_free(&b);
}

/* A mapping smaller than the BAR that was listed is not written into. */
static void
test_a_mapping_that_is_not_the_listed_bar_is_not_written(void)
{
	struct bench b;
	struct devinfo d;
	struct options o;
	const struct measure *m;

	reset();
	short_map = true;
	device(&d, "none", BAR_REG);
	options(&o, "0:13:1:0:20");
	bench_init(&b, 1);
	run(&b, &d, &o);
	m = find(&b, "bar.pci0:13:1:0.reg20.dev.write_bw_16");
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_MAP_REFUSED);
	if (m != NULL)
		CHECK(strstr(m->reason, "not the BAR that was listed") != NULL);
	CHECK(all_zero(ram, BAR_BYTES));
	bench_free(&b);
}

static void
test_a_driver_that_owns_the_device_is_never_written_to(void)
{
	struct bench b;
	struct devinfo d;
	struct options o;
	const struct measure *m;

	reset();
	device(&d, "nvidia", BAR_REG);
	options(&o, "0:13:1:0:20");
	bench_init(&b, 1);
	run(&b, &d, &o);
	CHECK(rw_requests == RW_READ_ROW);
	m = find(&b, "bar.pci0:13:1:0.reg20.dev.write_bw_16");
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_NOT_WRITABLE);
	if (m != NULL)
		CHECK(strstr(m->reason, "nvidia") != NULL);
	CHECK(all_zero(ram, BAR_BYTES));
	bench_free(&b);
}

static void
test_a_target_that_is_not_a_display_bar_is_said(void)
{
	struct bench b;
	struct devinfo d;
	struct options o;
	const struct measure *m;

	reset();
	device(&d, "none", BAR_REG);
	options(&o, "0:5:0:0:20");		/* no such device */
	bench_init(&b, 1);
	run(&b, &d, &o);
	CHECK(rw_requests == RW_READ_ROW);
	m = find(&b, "bar.pci0:5:0:0.reg20.write");
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_NO_DEVICE);
	if (m != NULL)
		CHECK(strstr(m->reason, "nothing was written") != NULL);
	bench_free(&b);
}

int
main(void)
{

	shm_fd = shm_open(SHM_ANON, O_RDWR, 0600);
	if (shm_fd < 0 || ftruncate(shm_fd, BAR_BYTES) != 0)
		return (EXIT_TEST_SETUP);
	ram = mmap(NULL, BAR_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd,
	    0);
	if (ram == MAP_FAILED)
		return (EXIT_TEST_SETUP);
	test_nothing_is_written_without_the_option();
	test_only_the_last_window_is_written();
	test_a_normal_attribute_is_never_stored_through();
	test_a_fault_is_a_result_and_stops_the_writes();
	test_a_fault_half_way_leaves_no_half_measure();
	test_a_mapping_that_is_not_the_listed_bar_is_not_written();
	test_a_driver_that_owns_the_device_is_never_written_to();
	test_a_target_that_is_not_a_display_bar_is_said();
	return (CHECK_DONE());
}
