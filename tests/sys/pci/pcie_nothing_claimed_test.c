/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The machine that no platform claims, which is every amd64 machine today,
 * behaves as stock: the registry has nothing to say of any bridge, the
 * mappings are off, every attribute asked is the attribute used (with the
 * table that amd64 has), no bridge keeps a window, and the knob left at auto
 * asks nothing.  One test holds all of it, with a registry whose only entry is
 * the framework's own, which claims nothing.
 */

#include <sys/param.h>

#include <stdint.h>

#include <atf-c.h>

#include <dev/pci/pcie_bridge_windows.h>
#include <dev/pci/pcie_device_mappings.h>
#include <dev/pci/pcie_ecam_knob.h>

/* Every mapping of these tests can write, unless a test says it cannot. */
#define	ACC_RW	PCIE_ACCESS_READ_WRITE

/* The framework's own entry: it claims nothing and detects nothing. */
static const struct pcie_platform none_platform = { .name = "none" };
PCIE_PLATFORM(none_platform);

/* The table that amd64 has: uncacheable stands for the three device ones. */
#define	UC	1
#define	WC	2
#define	WB	3
static const struct pcie_attrs amd64_like = { .uncacheable = UC,
    .write_combining = WC, .write_back = WB, .device = UC, .device_bulk = UC,
    .device_np = UC };

static bool
never_asked(void *arg __unused)
{

	return (false);
}

ATF_TC_WITHOUT_HEAD(nothing_claimed_is_stock);
ATF_TC_BODY(nothing_claimed_is_stock, tc)
{
	struct pcie_bridge_id id = { .oem_id = "TESTCO", .oem_table_id =
	    "TABLE   ", .segment = 0, .bus_start = 0, .bus_end = 0xff };
	struct pcie_bridge_resolved r;
	struct pcie_machine m;
	struct pcie_resolved res;
	enum pcie_enable enable;
	enum pcie_ecam_knob knob;
	int attr, window_page;
	bool known = false;

	/* The registry: nothing claims the machine or any bridge. */
	m = pcie_machine_scan();
	ATF_CHECK_EQ(m.nclaims, 0);
	ATF_CHECK(m.cannot_tell == NULL);
	r = pcie_bridge_resolve(&id);
	ATF_CHECK_EQ(r.nclaims, 0);
	ATF_CHECK_EQ(r.props.ecam_read, PCIE_ECAM_MODE_AS_ASKED);
	ATF_CHECK_EQ(r.props.windows, PCIE_WINDOWS_AS_ASKED);
	/* The knob left at auto: the mappings are off and nothing is said. */
	enable = pcie_enable_parse(NULL, &known);
	res = pcie_device_mappings_resolve(false, enable, known);
	ATF_CHECK(!res.active);
	ATF_CHECK_EQ(pcie_say(&res, false, false), PCIE_SAY_NONE);
	/* Every attribute asked of a mapping or a page is the one used. */
	for (attr = 0; attr <= WB + 1; attr++)
		for (window_page = 0; window_page < 2; window_page++)
			ATF_CHECK_EQ(pcie_memattr_decide(res.active,
			    &amd64_like, attr, ACC_RW, window_page != 0, never_asked,
			    NULL), attr);
	/* No bridge keeps a window, and the read knob asks nothing. */
	ATF_CHECK(!pcie_bridge_wants_keep(m.nclaims != 0, r.props.windows));
	knob = pcie_ecam_knob_parse(NULL, &known);
	ATF_CHECK_EQ(pcie_ecam_knob_resolve(r.props.ecam_read, knob),
	    PCIE_ECAM_MODE_AS_ASKED);
}

ATF_TP_ADD_TCS(tp)
{

	ATF_TP_ADD_TC(tp, nothing_claimed_is_stock);
	return (atf_no_error());
}
