/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>

#include <err.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>

#include "pciebench.h"

/* The program that the exec control starts: it does nothing and exits. */
#define	EXEC_PROGRAM	"/usr/bin/true"
/* The exit status of a child whose exec failed. */
#define	EXEC_FAILED	127

static void
ram_control(struct bench *b, const struct options *o)
{
	const char *id = "ram.copy";
	const char *title = "RAM copy bandwidth (memcpy of a large buffer)";
	char *src, *dst;
	uint64_t t0, t1;

	src = mmap(NULL, o->ram_bytes, PROT_READ | PROT_WRITE,
	    MAP_ANON | MAP_PRIVATE, -1, 0);
	dst = mmap(NULL, o->ram_bytes, PROT_READ | PROT_WRITE,
	    MAP_ANON | MAP_PRIVATE, -1, 0);
	if (src == MAP_FAILED || dst == MAP_FAILED) {
		bench_unavailable(b, id, title, UNAVAILABLE_ERROR,
		    "the buffers could not be allocated");
		if (src != MAP_FAILED)
			munmap(src, o->ram_bytes);
		if (dst != MAP_FAILED)
			munmap(dst, o->ram_bytes);
		return;
	}
	/* Touch every page first, so that the copy times the copy. */
	memset(src, 0x5a, o->ram_bytes);
	memset(dst, 0, o->ram_bytes);
	t0 = now_ns();
	for (int i = 0; i < o->ram_copies; i++)
		memcpy(dst, src, o->ram_bytes);
	t1 = now_ns();
	bench_add(b, id, title, "MiB/s", ROLE_CONTROL, DIR_HIGHER_IS_BETTER,
	    ((double)o->ram_bytes * o->ram_copies / BYTES_PER_MIB) /
	    ((double)(t1 - t0) / NS_PER_SEC));
	munmap(src, o->ram_bytes);
	munmap(dst, o->ram_bytes);
}

static void
exec_control(struct bench *b, const struct options *o)
{
	const char *id = "exec.loop";
	const char *title = "fork and exec of " EXEC_PROGRAM " (to completion)";
	uint64_t t0, t1;
	int done = 0;

	t0 = now_ns();
	for (int i = 0; i < o->exec_count; i++) {
		int status;
		pid_t pid = fork();

		if (pid < 0)
			break;
		if (pid == 0) {
			execl(EXEC_PROGRAM, "true", (char *)NULL);
			_exit(EXEC_FAILED);
		}
		if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status) ||
		    WEXITSTATUS(status) != 0)
			break;
		done++;
	}
	t1 = now_ns();
	if (done != o->exec_count) {
		bench_unavailable(b, id, title, UNAVAILABLE_ERROR,
		    "a fork or an exec failed before the loop was over");
		return;
	}
	bench_add(b, id, title, "execs/s", ROLE_CONTROL, DIR_HIGHER_IS_BETTER,
	    (double)done / ((double)(t1 - t0) / NS_PER_SEC));
}

void
ctl_run(struct bench *b, const struct options *o)
{

	if (o->do_ram)
		ram_control(b, o);
	else
		bench_unavailable(b, "ram.copy", "RAM copy bandwidth",
		    UNAVAILABLE_SKIPPED, "switched off by an option");
	if (o->do_exec)
		exec_control(b, o);
	else
		bench_unavailable(b, "exec.loop", "fork and exec",
		    UNAVAILABLE_SKIPPED, "switched off by an option");
}
