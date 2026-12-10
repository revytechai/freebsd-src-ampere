/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The parts of the write test that need no BAR: the reading of a target, the
 * pattern and its readback, the rule on drivers, the guarded call.
 */

#include <sys/mman.h>
#include <sys/types.h>
#include <sys/pciio.h>
#include <sys/param.h>

#include <dev/pci/pcireg.h>

#include <string.h>

#include "check.h"
#include "../pciebench.h"
#include "../shared/writepat.h"

#define	SPAN		8192
#define	WINDOWS		4
#define	WORDS		64
#define	PAIRS		(WORDS / WRITE_WORDS_PER_16)
#define	PAGE		4096
#define	LAST_WINDOW	(WINDOWS - 1)
#define	ODD_BAR_BYTES	(5 * SPAN + 77)
#define	STRAY_BIT	1
#define	STRAY_WORD	17
#define	DEV_BUS		13
#define	DEV_SLOT	1
#define	BAR_REG		PCIR_BAR(1)

/* The reads of the tool are linked in and never made here. */
bool
pci_cfg_read(int fd __unused, const struct pcisel *sel __unused,
    int reg __unused, int width __unused, uint32_t *out)
{

	*out = 0;
	return (false);
}

/* Targets that name no BAR: no register, one that is not a BAR, junk, empty. */
static const char *const bad_targets[] = { "0:13:1:0", "0:13:1:0:",
    "0:13:1:0:12", "0:13:1:0:40", "0:13:1:0:18", "0:13:1:0:x",
    "0:13:1:0:20x", ":20", "", NULL };

static void
test_parse(void)
{
	struct write_target t;

	CHECK(write_target_parse("0:13:1:0:20", &t));
	CHECK(t.sel.pc_bus == DEV_BUS && t.sel.pc_dev == DEV_SLOT &&
	    t.reg == BAR_REG);
	CHECK(write_target_parse("pci0:13:1:0:16", &t) && t.reg == PCIR_BAR(0));
	CHECK(write_target_parse("0:13:1:0:36", &t) &&
	    t.reg == PCIR_BAR(BARS_MAX - 1));
	for (size_t i = 0; i < nitems(bad_targets); i++)
		CHECK(!write_target_parse(bad_targets[i], &t));
}

static void
test_pattern_helpers(void)
{
	uint64_t a[WORDS];
	__uint128_t w[PAIRS];

	write_stores_8(a, WORDS, WRITE_PATTERN_SEED_8);
	CHECK(write_mismatches(a, WORDS, WRITE_PATTERN_SEED_8) == 0);
	CHECK(write_mismatches(a, WORDS, WRITE_PATTERN_SEED_16) == WORDS);
	a[STRAY_WORD] ^= STRAY_BIT;
	CHECK(write_mismatches(a, WORDS, WRITE_PATTERN_SEED_8) == 1);
	/* Sixteen-byte stores leave the same words as eight-byte stores. */
	memset(w, 0, sizeof(w));
	write_stores_16(w, PAIRS, WRITE_PATTERN_SEED_16);
	CHECK(write_mismatches((const uint64_t *)(const void *)w, WORDS,
	    WRITE_PATTERN_SEED_16) == 0);
	/* The last window of a BAR, and of one smaller than the span. */
	CHECK(write_window_offset(WINDOWS * SPAN, SPAN) == LAST_WINDOW * SPAN);
	CHECK(write_window_offset(SPAN, SPAN) == 0);
	CHECK(write_window_offset(SPAN - 1, SPAN) == 0);
	CHECK(write_window_offset(ODD_BAR_BYTES, SPAN) == WINDOWS * SPAN);
	CHECK(write_driver_ok("") && write_driver_ok("none") &&
	    write_driver_ok("vgapci"));
	CHECK(!write_driver_ok("nvidia") && !write_driver_ok("amdgpu") &&
	    !write_driver_ok("vgapci2"));
}

static void
touch(void *arg)
{

	*(volatile unsigned char *)arg = 1;
}

static void
test_guarded(void)
{
	unsigned char *page;
	unsigned char own = 0;
	uintptr_t addr = 0;

	CHECK(write_guarded(touch, &own, &addr));
	CHECK(own == 1);
	page = mmap(NULL, PAGE, PROT_NONE, MAP_ANON | MAP_PRIVATE, -1, 0);
	CHECK(page != MAP_FAILED);
	CHECK(!write_guarded(touch, page, &addr));
	CHECK(addr == (uintptr_t)page);
	/* The handler is gone again: a second call works as the first. */
	CHECK(write_guarded(touch, &own, &addr));
	munmap(page, PAGE);
}

int
main(void)
{

	test_parse();
	test_pattern_helpers();
	test_guarded();
	return (CHECK_DONE());
}
