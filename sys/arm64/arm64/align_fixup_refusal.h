/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Why the arm64 kernel alignment-fault fixup declined an access: the check
 * that refused it, and the words the console says it with.
 */

#ifndef	_ARM64_ALIGN_FIXUP_REFUSAL_H_
#define	_ARM64_ALIGN_FIXUP_REFUSAL_H_

/* The first check that refused an access, or none where it was emulated. */
enum af_refusal {
	AF_REFUSE_NONE = 0,		/* the access was emulated */
	AF_REFUSE_PC,			/* the pc is not in the kernel */
	AF_REFUSE_PC_ALIGN,		/* the pc is not a multiple of four */
	AF_REFUSE_CLASS,		/* a class that is not emulated */
	AF_REFUSE_FORM,			/* a form with no emulation */
	AF_REFUSE_PREFETCH,		/* a prefetch, which makes no access */
	AF_REFUSE_KEPT_REGISTER,	/* x18 to x28 would be changed */
	AF_REFUSE_ZVA_BLOCK,		/* the DC ZVA block is unusable */
	AF_REFUSE_FAULT_ADDRESS,	/* the fault is not in the access */
	AF_REFUSE_WRAP,			/* the access wraps the address space */
	AF_REFUSE_NOT_BULK_DEVICE,	/* part of it is not a bulk window */
	AF_REFUSE_COUNT			/* the number of reasons */
};

/*
 * The console line of a declined access: the faulting address, the program
 * counter, both as uintmax_t, and the reason (af_refusal_text()).
 * pcie_device_mappings(4) quotes it.
 */
#define	AF_DECLINED_FMT	\
	"alignment fault at %#jx (pc %#jx) not emulated: %s; " \
	"see pcie_device_mappings(4)\n"

/*
 * The console says that the fixup declined an access, and why, at most this
 * many times in a second: the usual panic report follows the first one.
 */
#define	AF_DECLINED_LINES_PER_SECOND	1

/* The reason in words, as the console says it. */
static __inline const char *
af_refusal_text(enum af_refusal why)
{

	switch (why) {
	case AF_REFUSE_NONE:
		return ("the access was emulated");
	case AF_REFUSE_PC:
		return ("the instruction is not at a kernel address");
	case AF_REFUSE_PC_ALIGN:
		return ("the instruction address is not aligned to four "
		    "bytes");
	case AF_REFUSE_CLASS:
		return ("not a load or store that is emulated");
	case AF_REFUSE_FORM:
		return ("a form with no emulation");
	case AF_REFUSE_PREFETCH:
		return ("a prefetch makes no access that can fault");
	case AF_REFUSE_KEPT_REGISTER:
		return ("the exception return would drop a change of x18 to "
		    "x28");
	case AF_REFUSE_ZVA_BLOCK:
		return ("the DC ZVA block is not a power of two of at least "
		    "eight bytes");
	case AF_REFUSE_FAULT_ADDRESS:
		return ("the fault address is not inside the decoded access");
	case AF_REFUSE_WRAP:
		return ("the access wraps around the address space");
	case AF_REFUSE_NOT_BULK_DEVICE:
		return ("part of the access is not a Device mapping of a bulk "
		    "window");
	case AF_REFUSE_COUNT:
		break;
	}
	return ("an unknown reason");
}

#endif	/* _ARM64_ALIGN_FIXUP_REFUSAL_H_ */
