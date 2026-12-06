/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * Userland test shim: <sys/platform_quirks.h> lives in the kernel source
 * tree, which cannot be put on the include path as a whole (its sys/
 * would shadow the system headers).  Tests that include a kernel header
 * using it add this directory with -I, and the kernel source tree with
 * -idirafter, which is where the framework headers it includes are.
 */
#include "../../../../sys/sys/platform_quirks.h"
