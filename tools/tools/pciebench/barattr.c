/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the tool says about the memory attribute of a mapping: which are the
 * Device ones (the only ones a store may go through) and what each is called.
 */

#include "pciebench.h"

bool
bar_attr_is_device(int memattr)
{

#ifdef __aarch64__
	return (memattr == VM_MEMATTR_DEVICE_nGnRnE ||
	    memattr == VM_MEMATTR_DEVICE_nGnRE ||
	    memattr == VM_MEMATTR_DEVICE_BULK);
#else
	/* The one uncached attribute of x86 (PAT): nothing gathers a store. */
	return (memattr == VM_MEMATTR_UNCACHEABLE);
#endif
}

const char *
memattr_name(int value)
{

#ifdef __aarch64__
	switch (value) {
	case VM_MEMATTR_DEVICE_nGnRnE:
		return ("device-nGnRnE");
	case VM_MEMATTR_UNCACHEABLE:
		return ("uncacheable");
	case VM_MEMATTR_WRITE_BACK:
		return ("write-back");
	case VM_MEMATTR_WRITE_THROUGH:
		return ("write-through (write-combining)");
	case VM_MEMATTR_DEVICE_nGnRE:
		return ("device-nGnRE");
	case VM_MEMATTR_TAGGED:
		return ("tagged");
	case VM_MEMATTR_DEVICE_BULK:
		return ("device-nGnRE-bulk");
	default:
		break;
	}
#else
	if (value == VM_MEMATTR_WRITE_COMBINING)
		return ("write-combining");
	if (value == VM_MEMATTR_UNCACHEABLE)
		return ("uncacheable");
#endif
	return ("unknown");
}
