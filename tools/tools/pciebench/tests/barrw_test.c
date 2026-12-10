/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The read-write row: a mapping that can be written through, asked as
 * write-combining and only ever read, measured beside the read-only ones.  The
 * test brings its own ioctl(), which hands the tool shared memory as the BAR, so
 * that no device is touched, and checks that the memory is never written.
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
#include "../pciebench.h"

#define	SPAN		8192
#define	BAR_REG		PCIR_BAR(1)
#define	LOADS		16
#define	EXIT_TEST_SETUP	2
#define	WINDOWS_MAX	4

static int shm_fd;
static unsigned char *ram;
static size_t windows;			/* the windows the BAR has */
static bool refuse_rw;			/* a read-write request is refused */
static int ro_granted, rw_granted;	/* what the kernel says it gave */
static int rw_requests;

bool
pci_cfg_read(int fd __unused, const struct pcisel *sel __unused, int reg,
    int width __unused, uint32_t *out)
{

	*out = (reg == PCIR_VENDOR) ? 0x1002 : (reg == PCIR_COMMAND) ?
	    PCIM_CMD_MEMEN : 0;
	return (true);
}

int
ioctl(int fd __unused, unsigned long req, ...)
{
	va_list ap;
	struct pci_bar_mmap *pbm;
	bool rw;

	va_start(ap, req);
	pbm = va_arg(ap, struct pci_bar_mmap *);
	va_end(ap);
	if (req != PCIOCBARMMAP) {
		errno = ENOTTY;
		return (-1);
	}
	rw = (pbm->pbm_flags & PCIIO_BAR_MMAP_RW) != 0;
	if (rw)
		rw_requests++;
	if (rw && refuse_rw) {
		errno = EBUSY;
		return (-1);
	}
	pbm->pbm_memattr = rw ? rw_granted : ro_granted;
	pbm->pbm_map_base = mmap(NULL, SPAN * windows, PROT_READ |
	    (rw ? PROT_WRITE : 0), MAP_SHARED, shm_fd, 0);
	if (pbm->pbm_map_base == MAP_FAILED)
		return (-1);
	pbm->pbm_map_length = SPAN * windows;
	pbm->pbm_bar_off = 0;
	pbm->pbm_bar_length = SPAN * windows;
	return (0);
}

static const struct measure *
find(const struct bench *b, const char *id)
{

	for (size_t i = 0; i < b->nm; i++)
		if (strcmp(b->m[i].id, id) == 0)
			return (&b->m[i]);
	return (NULL);
}

static void
reset(size_t nwin)
{

	memset(ram, 0, SPAN * WINDOWS_MAX);
	windows = nwin;
	refuse_rw = false;
	rw_requests = 0;
	ro_granted = VM_MEMATTR_UNCACHEABLE;
	rw_granted = VM_MEMATTR_DEVICE_BULK;
}

static bool
all_zero(const unsigned char *p, size_t n)
{

	for (size_t i = 0; i < n; i++)
		if (p[i] != 0)
			return (false);
	return (true);
}

/* Every measure of the row of this tag has a value and was never lost. */
static bool
all_rows_have_values(const struct bench *b, const char *tag)
{
	static const char *const id[] = { "stream_bw_first",
	    "stream_bw_second", "random_latency" };
	char name[MEASURE_ID_MAX];

	for (size_t i = 0; i < nitems(id); i++) {
		const struct measure *m;

		snprintf(name, sizeof(name), "bar.pci0:13:1:0.reg20.%s.%s", tag,
		    id[i]);
		m = find(b, name);
		if (m == NULL || m->nvalues != 1 || m->nfailed != 0 ||
		    m->unavailable != UNAVAILABLE_NONE)
			return (false);
	}
	return (true);
}

static void
run(struct bench *b)
{
	struct devinfo d;
	struct options o = { .do_bar = true, .bar_span = SPAN,
	    .rand_loads = LOADS };

	memset(&d, 0, sizeof(d));
	d.sel = (struct pcisel){ .pc_bus = 13, .pc_dev = 1 };
	d.class = PCIC_DISPLAY;
	d.display = true;
	d.nbar = 1;
	d.bar[0] = (struct bar){ .reg = BAR_REG, .prefetchable = true,
	    .enabled = true, .length = SPAN * windows };
	strlcpy(d.driver, "none", sizeof(d.driver));
	b->devs.dev = &d;
	b->devs.n = 1;
	bar_run(b, -1, &o);
	b->devs.dev = NULL;
	b->devs.n = 0;
}

static const struct mapping *
find_map(const struct bench *b, const char *asked, enum map_access access)
{

	for (size_t i = 0; i < b->nmap; i++)
		if (strcmp(b->map[i].asked, asked) == 0 &&
		    b->map[i].access == access)
			return (&b->map[i]);
	return (NULL);
}

static void
test_the_rw_row_is_measured_and_never_written(void)
{
	static const char *const id[] = { "stream_bw_first",
	    "stream_bw_second", "random_latency" };
	struct bench b;
	const struct measure *m;
	char name[MEASURE_ID_MAX];

	reset(WINDOWS_MAX);
	bench_init(&b, 1);
	run(&b);
	for (size_t i = 0; i < nitems(id); i++) {
		snprintf(name, sizeof(name), "bar.pci0:13:1:0.reg20.rw.%s",
		    id[i]);
		m = find(&b, name);
		CHECK(m != NULL);
		if (m != NULL)
			CHECK(m->nvalues == 1);
	}
	/* The read-only rows are still there, and each is its own measure. */
	CHECK(find(&b, "bar.pci0:13:1:0.reg20.wc.stream_bw_first") != NULL);
	CHECK(find(&b, "bar.pci0:13:1:0.reg20.uc.stream_bw_first") != NULL);
	CHECK(rw_requests == 1);
	/* The memory was handed out writable and is as it was. */
	CHECK(all_zero(ram, SPAN * WINDOWS_MAX));
	bench_free(&b);
}

static void
test_each_mapping_says_its_access_and_what_it_got(void)
{
	struct bench b;
	const struct mapping *m;

	reset(WINDOWS_MAX);
	bench_init(&b, 1);
	run(&b);
	CHECK(b.nmap == 3);
	m = find_map(&b, "write-combining", MAP_ACCESS_READ_ONLY);
	CHECK(m != NULL && m->granted_value == VM_MEMATTR_UNCACHEABLE);
	m = find_map(&b, "uncacheable", MAP_ACCESS_READ_ONLY);
	CHECK(m != NULL && m->granted_value == VM_MEMATTR_UNCACHEABLE);
	m = find_map(&b, "write-combining", MAP_ACCESS_READ_WRITE);
	CHECK(m != NULL && m->granted_value == VM_MEMATTR_DEVICE_BULK);
	if (m != NULL)
		CHECK_STR(m->granted, "device-nGnRE-bulk");
	CHECK_STR(map_access_word(MAP_ACCESS_READ_ONLY), "read-only");
	CHECK_STR(map_access_word(MAP_ACCESS_READ_WRITE), "read-write");
	CHECK_STR(map_access_word(MAP_ACCESS_COUNT), "invalid");
	bench_free(&b);
}

/* A kernel that refuses the read-write mapping costs the row, not the others. */
static void
test_a_refused_rw_mapping_leaves_the_others(void)
{
	struct bench b;
	const struct measure *m;

	reset(WINDOWS_MAX);
	refuse_rw = true;
	bench_init(&b, 1);
	run(&b);
	m = find(&b, "bar.pci0:13:1:0.reg20.rw.stream_bw_first");
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_MAP_REFUSED);
	if (m != NULL) {
		CHECK(strstr(m->reason, "PCIOCBARMMAP") != NULL);
		CHECK(strstr(m->reason, "written through") != NULL);
	}
	/* The others are measured, and not marked as lost. */
	CHECK(all_rows_have_values(&b, "wc"));
	CHECK(all_rows_have_values(&b, "uc"));
	CHECK(find_map(&b, "write-combining", MAP_ACCESS_READ_WRITE) == NULL);
	bench_free(&b);
}

/* Two windows are enough for the two read-only rows; the third row has none. */
static void
test_a_bar_with_two_windows_keeps_its_two_rows(void)
{
	struct bench b;
	const struct measure *m;

	reset(2);
	bench_init(&b, 1);
	run(&b);
	CHECK(all_rows_have_values(&b, "wc"));
	CHECK(all_rows_have_values(&b, "uc"));
	m = find(&b, "bar.pci0:13:1:0.reg20.rw.stream_bw_first");
	CHECK(m != NULL && m->unavailable == UNAVAILABLE_TOO_SMALL);
	if (m != NULL)
		CHECK(strstr(m->reason, "third") != NULL);
	CHECK(rw_requests == 0);
	bench_free(&b);
}

/* The boundary: with exactly three windows all three rows are measured. */
static void
test_a_bar_with_exactly_three_windows_measures_all_three(void)
{
	struct bench b;

	reset(3);
	bench_init(&b, 1);
	run(&b);
	CHECK(all_rows_have_values(&b, "wc"));
	CHECK(all_rows_have_values(&b, "uc"));
	CHECK(all_rows_have_values(&b, "rw"));
	CHECK(rw_requests == 1);
	bench_free(&b);
}

/* The three rows never read one window: each of the three is cold. */
static void
test_the_three_rows_take_windows_of_their_own(void)
{
	size_t width = 3;

	for (uint64_t run_no = 0; run_no < 4; run_no++)
		for (size_t a = 0; a < width; a++)
			for (size_t c = a + 1; c < width; c++)
				CHECK(bar_window_index(run_no, a, width, 16) !=
				    bar_window_index(run_no, c, width, 16));
}

int
main(void)
{

	shm_fd = shm_open(SHM_ANON, O_RDWR, 0600);
	if (shm_fd < 0 || ftruncate(shm_fd, SPAN * WINDOWS_MAX) != 0)
		return (EXIT_TEST_SETUP);
	ram = mmap(NULL, SPAN * WINDOWS_MAX, PROT_READ | PROT_WRITE,
	    MAP_SHARED, shm_fd, 0);
	if (ram == MAP_FAILED)
		return (EXIT_TEST_SETUP);
	test_the_rw_row_is_measured_and_never_written();
	test_each_mapping_says_its_access_and_what_it_got();
	test_a_refused_rw_mapping_leaves_the_others();
	test_a_bar_with_two_windows_keeps_its_two_rows();
	test_a_bar_with_exactly_three_windows_measures_all_three();
	test_the_three_rows_take_windows_of_their_own();
	return (CHECK_DONE());
}
