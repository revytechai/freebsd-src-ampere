/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Weird tests of the target of the alignment fault fixup: every edge of the
 * device, every hole of the pages, the piecewise access at every alignment,
 * the extension arithmetic and the attribute bytes.
 */

#include <sys/param.h>
#include <sys/mman.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "align_fixup_emul.h"

#include <atf-c.h>

#include "weird_fixup_verdict.h"

/*
 * The target check, at every edge: the access in the arena exactly, one
 * byte before it, one byte after it; the faulting address at either end of
 * the access and one byte outside; lengths of every size; and an access
 * that wraps around the end of the address space.
 */
ATF_TC_WITHOUT_HEAD(weird_target_every_edge);
ATF_TC_BODY(weird_target_every_edge, tc)
{
	static const uint64_t lens[] = { 1, 2, 4, 8, 16, 64, PAGE, PAGE + 1,
	    2 * PAGE, ARENA_SIZE };
	uint64_t starts[4], addr, len, fars[4];
	unsigned int l, a, f;
	int want;

	arena_setup();
	for (l = 0; l < nitems(lens); l++) {
		len = lens[l];
		starts[0] = arena_base - 1;
		starts[1] = arena_base;
		starts[2] = arena_base + ARENA_SIZE - len;
		starts[3] = arena_base + ARENA_SIZE - len + 1;
		for (a = 0; a < nitems(starts); a++) {
			addr = starts[a];
			fars[0] = addr - 1;
			fars[1] = addr;
			fars[2] = addr + len - 1;
			fars[3] = addr + len;
			for (f = 0; f < nitems(fars); f++) {
				want = in_arena(addr, len) && fars[f] >= addr &&
				    fars[f] - addr < len;
				ATF_CHECK_MSG(af_target_ok(addr, len, fars[f],
				    0, device_oracle, NULL) == want, "len "
				    "%ju start %u far %u", (uintmax_t)len, a,
				    f);
			}
		}
	}
	/* Wrapping: the last byte is before the first. */
	ATF_CHECK(!af_target_ok(UINT64_MAX, 2, UINT64_MAX, 0, device_oracle,
	    NULL));
	ATF_CHECK(!af_target_ok(UINT64_MAX - 3, 8, UINT64_MAX - 3, 0,
	    device_oracle, NULL));
	ATF_CHECK(!af_target_ok(arena_base, UINT64_MAX, arena_base, 0,
	    device_oracle, NULL));
	/* A length of nothing contains no faulting address. */
	ATF_CHECK(!af_target_ok(arena_base, 0, arena_base, 0, device_oracle,
	    NULL));
	/* The same where everything is Device: the rules stand on their own. */
	ATF_CHECK(!af_target_ok(UINT64_MAX, 2, UINT64_MAX, 0,
	    device_everywhere, NULL));
	ATF_CHECK(!af_target_ok(UINT64_MAX - 3, 8, UINT64_MAX - 3, 0,
	    device_everywhere, NULL));
	ATF_CHECK(!af_target_ok(0x1000, UINT64_MAX, 0x1000, 0,
	    device_everywhere, NULL));
	ATF_CHECK(af_target_ok(UINT64_MAX - 7, 8, UINT64_MAX, 0,
	    device_everywhere, NULL));
	ATF_CHECK(!af_target_ok(0x1000, 8, 0x1008, 0, device_everywhere,
	    NULL));
	ATF_CHECK(af_target_ok(0x1000, 8, 0x1007, 0, device_everywhere, NULL));
}

/*
 * A page of Normal memory anywhere inside an access, or at either end of
 * it, refuses the access: for every length from a few bytes to several
 * pages, every start inside a page, every page of the span as the hole.
 */
ATF_TC_WITHOUT_HEAD(weird_target_every_page_hole);
ATF_TC_BODY(weird_target_every_page_hole, tc)
{
	static const uint64_t starts[] = { 0, 1, 7, 8, PAGE - 8, PAGE - 1 };
	static const uint64_t lens[] = { 1, 8, 9, PAGE, PAGE + 1, 2 * PAGE,
	    2 * PAGE + 9, 4 * PAGE, 5 * PAGE + 1 };
	const uint64_t span = 0x40000000ULL;
	uint64_t addr, len, last, far;
	unsigned int s, l, h;
	int want;

	for (s = 0; s < nitems(starts); s++)
	for (l = 0; l < nitems(lens); l++)
	for (h = 0; h < 8; h++) {
		addr = span + starts[s];
		len = lens[l];
		last = addr + len - 1;
		hole_page = span + h * PAGE;
		/* The fault is at the first byte, the last, or in between. */
		for (far = addr; far <= last; far += len > 1 ? len - 1 : 1) {
			/* The hole is in the access when it holds a byte of it. */
			want = !(hole_page + PAGE > addr && hole_page <= last);
			ATF_CHECK_MSG(af_target_ok(addr, len, far, 0,
			    device_with_hole, NULL) == want, "start +%ju len "
			    "%ju hole page %u", (uintmax_t)starts[s],
			    (uintmax_t)len, h);
			if (len == 1)
				break;
		}
	}
}

/* The piecewise memory access against a byte array, at every alignment. */
ATF_TC_WITHOUT_HEAD(weird_piecewise_access_every_alignment);
ATF_TC_BODY(weird_piecewise_access_every_alignment, tc)
{
	uint8_t shadow[ARENA_SIZE];
	uint64_t v, got;
	unsigned int n, off, i, t, k;
	uint64_t a;

	arena_setup();
	rng_seed(5);
	for (t = 0; t < 2000; t++)
	for (n = 1; n <= 8; n++)
	for (off = 0; off < 16; off++) {
		for (i = 0; i < ARENA_SIZE; i++)
			arena[i] = shadow[i] = (uint8_t)rng32();
		v = rng64();
		a = arena_base + 64 + off;
		mem_write(a, n, v);
		for (k = 0; k < n; k++)
			shadow[64 + off + k] = (uint8_t)(v >> (8 * k));
		ATF_REQUIRE_MSG(memcmp(arena, shadow, ARENA_SIZE) == 0,
		    "write %u at +%u: not exactly the bytes asked", n, off);
		got = mem_read(a, n);
		ATF_REQUIRE_MSG(got == (n == 8 ? v : v & ((1ULL << (8 * n)) - 1)),
		    "read %u at +%u", n, off);
	}
}

/* Sign extension and register extension against arithmetic. */
ATF_TC_WITHOUT_HEAD(weird_extension_arithmetic);
ATF_TC_BODY(weird_extension_arithmetic, tc)
{
	static const unsigned int amounts[] = { 0, 1, 2, 3 };
	uint64_t v, want;
	unsigned int bits, opt, i, k;

	rng_seed(6);
	for (i = 0; i < 20000; i++) {
		v = rng64();
		bits = 1 + below(64);
		ATF_CHECK_EQ(sext(v, bits), ref_sext(v, bits));
		for (opt = 0; opt < 16; opt++)
			for (k = 0; k < nitems(amounts); k++) {
				switch (opt) {
				case 2:
					want = (uint64_t)(uint32_t)v;
					break;
				case 3:
				case 7:
					want = v;
					break;
				case 6:
					want = (uint64_t)(int64_t)(int32_t)v;
					break;
				default:
					want = 0;
					break;
				}
				if (opt == 2 || opt == 3 || opt == 6 ||
				    opt == 7)
					want <<= amounts[k];
				ATF_CHECK_EQ(extend_reg(v, opt, amounts[k]), want);
			}
	}
	/* The edges of sext: one bit, and all the bits. */
	ATF_CHECK_EQ(sext(1, 1), UINT64_MAX);
	ATF_CHECK_EQ(sext(0, 1), 0);
	ATF_CHECK_EQ(sext(UINT64_MAX, 64), UINT64_MAX);
	ATF_CHECK_EQ(sext(1ULL << 63, 64), 1ULL << 63);
}

/*
 * The attribute the MMU reports for the address: the attribute byte of
 * the memory, as MAIR_EL1 holds it (the encoding, not an index).  Only the
 * byte counts, and of all 256 values those whose upper nibble is 0000 are
 * Device, of any kind; no Normal attribute is.
 */
ATF_TC_WITHOUT_HEAD(weird_attribute_bytes);
ATF_TC_BODY(weird_attribute_bytes, tc)
{
	static const unsigned int normal[] = { 0x44, 0xbb, 0xf0, 0xff, 0x4f,
	    0x10, 0x80 };
	uint64_t a;
	unsigned int v, hi;

	for (v = 0; v < 256; v++)
		for (hi = 0; hi < 3; hi++) {
			a = ((uint64_t)hi << 8) | v;
			a |= (uint64_t)hi << 56;
			ATF_CHECK_MSG(af_attr_is_device(a) == ((v & 0xf0) == 0),
			    "attribute 0x%jx", (uintmax_t)a);
		}
	for (v = 0; v < nitems(normal); v++)
		ATF_CHECK(!af_attr_is_device(normal[v]));
	/* Device-nGRE and Device-GRE are Device, as the Device ones are. */
	ATF_CHECK(af_attr_is_device(0x08));
	ATF_CHECK(af_attr_is_device(0x0c));
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, weird_target_every_edge);
	ATF_TP_ADD_TC(tp, weird_target_every_page_hole);
	ATF_TP_ADD_TC(tp, weird_piecewise_access_every_alignment);
	ATF_TP_ADD_TC(tp, weird_extension_arithmetic);
	ATF_TP_ADD_TC(tp, weird_attribute_bytes);
	return (atf_no_error());
}
