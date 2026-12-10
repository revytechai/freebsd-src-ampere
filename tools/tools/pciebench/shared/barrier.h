/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The barrier between a store through one mapping of a window and a load
 * through another mapping of the same window: the architecture orders accesses
 * made through different translations only with one.  For the tool; the kernel
 * module has its own barrier from the kernel.
 */

#ifndef _PCIEBENCH_BARRIER_H_
#define	_PCIEBENCH_BARRIER_H_

static inline void
window_barrier(void)
{

#if defined(__aarch64__)
	__asm__ __volatile__("dsb sy" ::: "memory");
#elif defined(__x86_64__) || defined(__i386__)
	__asm__ __volatile__("mfence" ::: "memory");
#else
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

#endif	/* _PCIEBENCH_BARRIER_H_ */
