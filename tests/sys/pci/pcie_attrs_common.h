/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * What the tests of an architecture's table of attributes share: how many
 * distinct values the six attributes of the rule have in it, and that each
 * attribute has the name that the kernel gives it.
 */

#ifndef	_TESTS_SYS_PCI_PCIE_ATTRS_COMMON_H_
#define	_TESTS_SYS_PCI_PCIE_ATTRS_COMMON_H_

#include <sys/param.h>

#include <atf-c.h>

#include <dev/pci/pcie_device_mappings.h>

/* The number of distinct values among the six attributes of the rule. */
static __inline u_int
pcie_attrs_distinct(const struct pcie_attrs *a)
{
	const int v[] = { a->uncacheable, a->write_combining, a->write_back,
	    a->device, a->device_bulk, a->device_np };
	u_int i, j, n = 0;

	for (i = 0; i < nitems(v); i++) {
		for (j = 0; j < i; j++)
			if (v[j] == v[i])
				break;
		if (j == i)
			n++;
	}
	return (n);
}

/*
 * The two cases that every architecture's table has: it has "ndistinct"
 * distinct values, and each attribute has the name that the kernel gives it,
 * as the initializer that follows says.  "fill" is the table's function.
 */
#define	PCIE_ATTRS_TESTS(distinct_case, names_case, fill, ndistinct, ...) \
ATF_TC_WITHOUT_HEAD(distinct_case);					\
ATF_TC_BODY(distinct_case, tc)						\
{									\
	struct pcie_attrs a;						\
									\
	fill(&a);							\
	ATF_CHECK_EQ(pcie_attrs_distinct(&a), (ndistinct));		\
}									\
ATF_TC_WITHOUT_HEAD(names_case);					\
ATF_TC_BODY(names_case, tc)						\
{									\
	const struct pcie_attrs want = __VA_ARGS__;			\
	struct pcie_attrs a;						\
									\
	fill(&a);							\
	ATF_CHECK_EQ(a.uncacheable, want.uncacheable);			\
	ATF_CHECK_EQ(a.write_combining, want.write_combining);		\
	ATF_CHECK_EQ(a.write_back, want.write_back);			\
	ATF_CHECK_EQ(a.device, want.device);				\
	ATF_CHECK_EQ(a.device_bulk, want.device_bulk);			\
	ATF_CHECK_EQ(a.device_np, want.device_np);			\
}

#endif	/* _TESTS_SYS_PCI_PCIE_ATTRS_COMMON_H_ */
