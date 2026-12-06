/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 REVYTECH, Inc.
 * Copyright (c) 2026 Mark LaPointe
 */

/*
 * The machine-dependent part of the platform quirk registry on arm64: which
 * bus the machine was booted with, the report of the nexus about the ACPI
 * tables, and the system initializations that start the decision.  The
 * registry itself is in sys/dev/platform_quirks/.
 *
 * When it is decided.  The decision (the identity of the platform, the
 * quirks in effect and the reason) is made once, by the first caller that
 * asks for it, and before any device can map a PCIe BAR:
 *
 *  - On an ACPI boot the arm64 nexus tells us, from nexus_acpi_probe(),
 *    that the ACPI tables are usable (platform_quirks_acpi_tables()).  That
 *    runs when the root bus is configured, before the nexus children, and
 *    so before every PCI host bridge and every device below them attach.
 *    This is where the identity of the platform is read.  Nothing here can
 *    run earlier, because the tables do not exist earlier, and nothing
 *    that maps a BAR can run before it, because it has to attach below the
 *    nexus.  Until then an ACPI boot reads as "the safety quirks are in
 *    effect", the fail-safe answer.
 *  - Without ACPI (a device tree boot) there is no ACPI table and no
 *    ACPICA state: a SYSINIT before the root bus is configured decides,
 *    and does not call ACPICA.
 *  - If the nexus reports that the ACPI tables are not usable, or never
 *    reports (the last SYSINIT says so), an ACPI boot cannot be told
 *    apart from a platform that needs the safety quirks: it fails safe,
 *    with them in effect, and does not call ACPICA.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/platform_quirks.h>

#include <machine/machdep.h>

/*
 * Is this an ACPI boot?  The bus method is set in initarm(), long before
 * anything here runs.
 */
int
platform_quirks_md_bus_is_acpi(void)
{

	return (arm64_bus_method == ARM64_BUS_ACPI);
}

/*
 * The arm64 nexus calls this once the ACPI tables are usable (or known not
 * to be), before any device below it attaches.  The first report counts.
 */
void
platform_quirks_acpi_tables(int usable)
{

	platform_quirks_acpi_report(usable);
}

/*
 * Without ACPI, decide at SI_ORDER_SECOND of SI_SUB_CONFIGURE, which runs
 * before the root bus is configured (configure2 is SI_ORDER_THIRD in
 * autoconf.c), so that the decision precedes every device attach.  An ACPI
 * boot is not decided here, it waits for the nexus.
 */
static void
platform_quirks_early(void *arg __unused)
{

	if (arm64_bus_method == ARM64_BUS_FDT)
		platform_quirks_decide_now();
}
SYSINIT(platform_quirks_early, SI_SUB_CONFIGURE, SI_ORDER_SECOND,
    platform_quirks_early, NULL);

/*
 * A safety net, not the mechanism: if nothing has reported by the time
 * the system is up, there are no usable ACPI tables.
 */
static void
platform_quirks_last(void *arg __unused)
{

	platform_quirks_acpi_tables(0);
}
SYSINIT(platform_quirks_last, SI_SUB_LAST, SI_ORDER_ANY, platform_quirks_last,
    NULL);
