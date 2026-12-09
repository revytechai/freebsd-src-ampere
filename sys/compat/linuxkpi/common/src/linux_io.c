/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The bulk copies and fills to and from the I/O side of arm64: aligned
 * accesses only where the Device mappings of PCIe windows are in effect, and
 * memcpy() and memset() elsewhere.  See pcie_device_mappings(4).  Every access
 * to the I/O side is a __raw_readb(), __raw_readq(), __raw_writeb() or
 * __raw_writeq(), which a test counts.
 */

#include <sys/param.h>
#include <sys/systm.h>

#include <machine/md_var.h>

#include <linux/io.h>

void
memcpy_fromio(void *to, const volatile void *from, size_t count)
{
	const volatile uint8_t *f = from;
	uint8_t *t = to;

	if (!arm64_pcie_device_mappings_active()) {
		memcpy(to, (const void *)(uintptr_t)from, count);
		return;
	}
	while (count > 0 && ((uintptr_t)f & (sizeof(uint64_t) - 1)) != 0) {
		*t++ = __raw_readb(f++);
		count--;
	}
	while (count >= sizeof(uint64_t)) {
		uint64_t v = __raw_readq(f);
		__builtin_memcpy(t, &v, sizeof(v));
		t += sizeof(v); f += sizeof(v); count -= sizeof(v);
	}
	while (count > 0) {
		*t++ = __raw_readb(f++);
		count--;
	}
	__io_ar();
}

void
memcpy_toio(volatile void *to, const void *from, size_t count)
{
	volatile uint8_t *t = to;
	const uint8_t *f = from;

	if (!arm64_pcie_device_mappings_active()) {
		memcpy(__DEVOLATILE(void *, to), from, count);
		return;
	}
	__io_bw();
	while (count > 0 && ((uintptr_t)t & (sizeof(uint64_t) - 1)) != 0) {
		__raw_writeb(*f++, t++);
		count--;
	}
	while (count >= sizeof(uint64_t)) {
		uint64_t v;

		__builtin_memcpy(&v, f, sizeof(v));
		__raw_writeq(v, t);
		t += sizeof(v); f += sizeof(v); count -= sizeof(v);
	}
	while (count > 0) {
		__raw_writeb(*f++, t++);
		count--;
	}
	__io_aw();
}

void
memset_io(volatile void *to, int c, size_t count)
{
	volatile uint8_t *t = to;
	/* The byte in every lane of a 64-bit word. */
	uint64_t v = (uint8_t)c * UINT64_C(0x0101010101010101);

	if (!arm64_pcie_device_mappings_active()) {
		memset(__DEVOLATILE(void *, to), c, count);
		return;
	}
	__io_bw();
	while (count > 0 && ((uintptr_t)t & (sizeof(uint64_t) - 1)) != 0) {
		__raw_writeb((uint8_t)c, t++);
		count--;
	}
	while (count >= sizeof(uint64_t)) {
		__raw_writeq(v, t);
		t += sizeof(v); count -= sizeof(v);
	}
	while (count > 0) {
		__raw_writeb((uint8_t)c, t++);
		count--;
	}
	__io_aw();
}
