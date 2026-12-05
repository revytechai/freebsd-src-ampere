<!--
SPDX-License-Identifier: BSD-2-Clause

Copyright (c) 2026 REVYTECH, Inc.
Copyright (c) 2026 Mark LaPointe
-->

# Platform quirk registry

A platform can need the kernel to do something other than what it does
everywhere else: read the PCIe configuration space in another width, map
the device windows with another memory attribute, emulate the alignment
faults that its memory takes.  Such a platform is a row of a registry:
how it is recognised, what it is called, the quirks it needs, and the
reference that says so.

The registry is generic.  A fix asks for a quirk by its bit, with
`platform_quirk_enabled(PQ_...)`, and never for a platform, so that a
correction on another system is one more row and no change to the fix.

## What this changes

`sys/sys/platform_quirks.h` holds the registry: the quirks a platform
can have, the ways a platform can be recognised (the OEM fields of an
ACPI table, the SMBIOS system information, the `compatible` property of
the device tree), the table of the platforms, and the rules that decide
the quirks once.  `sys/arm64/arm64/platform_quirks.c` holds the decision
and the sysctls.

The arm64 lookup fills in the identity of the platform from the MCFG
table on an ACPI boot, and from the root node of the device tree on a
boot without ACPI.  The SMBIOS matcher, and the ACPI tables other than
the MCFG one, are there for a lookup that reads them.

The decision is made once, before any device below the root bus attaches:
on an ACPI boot when the arm64 nexus reports that the ACPI tables are
usable, and on a boot without ACPI (a device tree boot) by a system
initialization that runs before the root bus is configured.  ACPICA is
never called on a boot without ACPI.

A platform that cannot be told apart is not a platform that needs
nothing: when the tables exist but cannot be read, the decision fails
safe and every safety quirk is in effect.

## The quirks

| Name                     | What it does                                             |
|--------------------------|----------------------------------------------------------|
| `pcie_ecam_32bit_reads`  | the PCIe configuration space is read as aligned 32-bit reads of the ECAM window, because the narrow reads of the platform return wrong data |
| `pcie_device_mappings`   | an uncacheable or write-combining kernel mapping of a PCIe window is Device-nGnRE, because a write with discontiguous byte enables to a Normal mapping can go to the wrong address |
| `align_fixup`            | the kernel emulates the alignment faults the platform takes on Device memory |

## Controls

`hw.platform.name` is the name of the platform, `hw.platform.quirks` the
names of the quirks that are in effect, and `hw.platform.reason` why the
quirks are what they are: `matched`, `not matched`,
`tables unreadable (fail safe)`, `identity table absent (fail safe)` or
`no ACPI (device tree)`.  Before the
decision is made the reason is `not yet decided`, and the name and the
quirks are `undecided`.

`hw.platform.pcie_mappings` is the knob of the forced device mappings, and
`machdep.align_fixup` the knob of the alignment fault fixup.  Both take a
word, `auto`, `on` or `off`, never a number; where the platform needs the
quirk, `off` is refused, the value is then `auto`, because the platform
decides, and the refusal is said on the console.  Each knob has a
`_values` knob that lists the words it takes, and an `_active` knob that
says, as `on` or `off`, whether the fix is in effect.  The knobs are described in
`README.ampere-pcie-mappings.md` and in `platform_quirks(4)`.

The kernel prints one line at boot when a platform was recognised:

```
platform: <the platform>: <the quirks in effect> (<the reference>)
```

A platform whose row carries no quirk yet is recognised, and the line
says that no quirk is in effect and that the fix the reference names is
not in this kernel, so that a reader can tell a platform that needs
nothing from a platform whose fix is missing.  Nothing is
printed on a machine that was read and matched no row, unless it is of the
same vendor as a row (the same ACPI OEM id, SMBIOS manufacturer or device
tree vendor prefix): then the line says that its firmware is not in the
registry and that no quirk is in effect, so that a near miss is not
silent.  A platform whose
tables could not be read says that the quirks are in effect, to be safe,
and what to check: the firmware tables.

## How to add a platform

1. Add a row to the registry in `sys/sys/platform_quirks.h`, with the way
   the platform is recognised, its name, the quirks it needs and the
   reference that says so.  The fields are compared over their full
   width: a variant of a platform is not matched until it has been
   verified on hardware.
2. Give the quirks the platform needs to the fix that acts on them.  A
   fix asks for a quirk by its bit, with `platform_quirk_enabled()`, and
   never for a platform.
3. Add a test to `tests/sys/platformquirks`, with the identity of the
   platform, with an identity that is close to it but is not it, and
   with the quirks that are expected.

## Tests

`tests/sys/platformquirks` is a user-space ATF test and needs no
hardware.  It covers the matcher (the platforms of the registry, the near
misses, the other machines, and the device tree) and the decision (that
it is made once, that everybody waits for it, and that it fails safe).

## See also

`share/man/man4/man4.aarch64/platform_quirks.4`,
`README.ampere-ecam.md` and `README.ampere-pcie-mappings.md`.
