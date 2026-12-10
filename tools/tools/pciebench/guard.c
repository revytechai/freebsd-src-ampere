/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * A call that may fault, run so that the fault is a result: SIGBUS and SIGSEGV
 * are caught for the length of the call, the address and the signal are kept,
 * and the call is left by a jump.  A Device mapping refuses an unaligned access
 * with SIGBUS; a mapping that cannot write refuses a store with SIGSEGV.
 */

#include <sys/types.h>

#include <setjmp.h>
#include <signal.h>
#include <string.h>

#include "pciebench.h"

static sigjmp_buf guard_jump;
static volatile uintptr_t guard_addr;
static volatile int guard_signal;

static void
guard_fault(int sig, siginfo_t *si, void *ctx __unused)
{

	guard_addr = (uintptr_t)si->si_addr;
	guard_signal = sig;
	siglongjmp(guard_jump, 1);
}

bool
write_guarded(void (*fn)(void *), void *arg, uintptr_t *addr)
{
	struct sigaction sa, old_bus, old_segv;
	bool ok = true;

	memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = guard_fault;
	sa.sa_flags = SA_SIGINFO;
	sigemptyset(&sa.sa_mask);
	guard_signal = 0;
	sigaction(SIGBUS, &sa, &old_bus);
	sigaction(SIGSEGV, &sa, &old_segv);
	if (sigsetjmp(guard_jump, 1) == 0)
		fn(arg);
	else
		ok = false;
	sigaction(SIGBUS, &old_bus, NULL);
	sigaction(SIGSEGV, &old_segv, NULL);
	if (!ok && addr != NULL)
		*addr = guard_addr;
	return (ok);
}

int
guard_last_signal(void)
{

	return (guard_signal);
}
