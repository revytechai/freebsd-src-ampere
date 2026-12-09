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


#include "align_fixup_emul.h"
#include "align_fixup_oracle.h"

static uint8_t buf[128] __aligned(64);

static __inline int
emu(uint32_t insn, struct af_regs *r, uint64_t far)
{
	return (af_emulate(insn, r, far, 64, isdev, NULL, NULL));
}

static __inline void
regs_init(struct af_regs *r)
{
	u_int i;

	for (i = 0; i < AF_NREG; i++)
		r->x[i] = 0x1000 + i;
	r->sp = 0x2000;
	dev_default = (struct dev_model)DEV_MODEL_INIT;
}

#endif	/* _ALIGN_FIXUP_MODEL_H_ */
