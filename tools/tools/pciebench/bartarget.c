/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The BARs that --allow-write names: the parse of "domain:bus:slot:function:
 * register", and whether a BAR is one of them.  No store is made here.
 */

#include <sys/types.h>
#include <sys/pciio.h>

#include <dev/pci/pcireg.h>

#include <sys/param.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pciebench.h"

/* The room for a selector with the word before it, as the user may type it. */
#define	WRITE_SEL_ARG_MAX	(SEL_TEXT_MAX + 8)

bool
write_target_parse(const char *arg, struct write_target *t)
{
	char sel[WRITE_SEL_ARG_MAX];
	const char *colon;
	char *end;
	unsigned long reg;
	size_t n;

	if (arg == NULL || (colon = strrchr(arg, ':')) == NULL)
		return (false);
	n = (size_t)(colon - arg);
	if (n == 0 || n >= sizeof(sel))
		return (false);
	memcpy(sel, arg, n);
	sel[n] = '\0';
	if (!sel_parse(sel, &t->sel) || colon[1] < '0' || colon[1] > '9')
		return (false);
	reg = strtoul(colon + 1, &end, 10);
	if (*end != '\0' || reg < PCIR_BAR(0) || reg > PCIR_BAR(BARS_MAX - 1) ||
	    reg % sizeof(uint32_t) != 0)
		return (false);
	t->reg = (int)reg;
	return (true);
}

bool
write_target_allowed(const struct options *o, const struct pcisel *sel,
    int reg)
{

	for (size_t i = 0; i < o->nallow; i++)
		if (o->allow[i].reg == reg && sel_equal(&o->allow[i].sel, sel))
			return (true);
	return (false);
}
