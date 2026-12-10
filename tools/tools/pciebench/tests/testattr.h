/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The attribute a mapping is reported as having, by what the tool accepts for a
 * store: the Device one is accepted by bar_attr_is_device(), the other is not.
 * They are the architecture's own: on x86 the Device one is the uncacheable
 * attribute and the other is write-combining.
 */

#ifndef _PCIEBENCH_TESTS_TESTATTR_H_
#define	_PCIEBENCH_TESTS_TESTATTR_H_

#ifdef __aarch64__
#define	FB_ATTR_DEVICE	VM_MEMATTR_DEVICE_BULK
#define	FB_ATTR_NORMAL	VM_MEMATTR_UNCACHEABLE
#else
#define	FB_ATTR_DEVICE	VM_MEMATTR_UNCACHEABLE
#define	FB_ATTR_NORMAL	VM_MEMATTR_WRITE_COMBINING
#endif

#endif	/* _PCIEBENCH_TESTS_TESTATTR_H_ */
