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
	AF_REFUSE_CLASS,		/* a class that is not emulated */
	AF_REFUSE_FORM,			/* a form with no emulation */
	AF_REFUSE_PREFETCH,		/* a prefetch, which makes no access */
	AF_REFUSE_KEPT_REGISTER,	/* x18 to x28 would be changed */
	AF_REFUSE_ZVA_BLOCK,		/* the DC ZVA block is unusable */
	AF_REFUSE_FAULT_ADDRESS,	/* the fault is not in the access */
	AF_REFUSE_WRAP,			/* the access wraps the address space */
	AF_REFUSE_NOT_DEVICE,		/* part of the access is not Device */
	AF_REFUSE_COUNT			/* the number of reasons */
};

/* The reason in words, as the console says it. */
static __inline const char *
af_refusal_text(enum af_refusal why)
{

	switch (why) {
	case AF_REFUSE_NONE:
		return ("the access was emulated");
	case AF_REFUSE_PC:
		return ("the instruction is not at a kernel address");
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
	case AF_REFUSE_NOT_DEVICE:
		return ("part of the access is not Device memory");
	case AF_REFUSE_COUNT:
		break;
	}
	return ("an unknown reason");
}

#endif	/* _ARM64_ALIGN_FIXUP_REFUSAL_H_ */
