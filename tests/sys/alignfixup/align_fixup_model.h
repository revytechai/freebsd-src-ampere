/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the tests of the alignment fault fixup share: the memory that stands
 * for Device memory, the oracle that says whether an address is Device, and
 * the helpers that run the emulator on a register file.
 */

#ifndef	_ALIGN_FIXUP_MODEL_H_
#define	_ALIGN_FIXUP_MODEL_H_

#include <errno.h>
#include <string.h>

#include <sys/platform_quirks.h>

#include "align_fixup_emul.h"

static uint8_t buf[128] __aligned(64);

/* The decoder's Device-memory oracle: a test knob. */
static int dev_answer;
static int dev_calls;
/* Nonzero: addresses at or above it are not Device memory. */
static uint64_t dev_limit;
/* Nonzero: the page starting here is not Device memory. */
static uint64_t dev_hole;

static __inline int
isdev(uint64_t addr, int write, void *arg)
{
	(void)addr; (void)write; (void)arg;
	dev_calls++;
	if (dev_limit != 0 && addr >= dev_limit)
		return (0);
	if (dev_hole != 0 && addr - dev_hole < 0x1000)
		return (0);
	return (dev_answer);
}

static __inline int
emu(uint32_t insn, struct af_regs *r, uint64_t far)
{
	return (af_emulate(insn, r, far, 64, isdev, NULL));
}

static __inline void
regs_init(struct af_regs *r)
{
	u_int i;

	for (i = 0; i < 31; i++)
		r->x[i] = 0x1000 + i;
	r->x[31] = 0;
	r->sp = 0x2000;
	dev_answer = 1;
	dev_calls = 0;
	dev_limit = 0;
	dev_hole = 0;
}

#endif	/* _ALIGN_FIXUP_MODEL_H_ */
