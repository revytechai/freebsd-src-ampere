<!--
SPDX-License-Identifier: BSD-2-Clause

Copyright (c) 2026 REVYTECH, Inc.
Copyright (c) 2026 Mark LaPointe
-->

# Platform quirk registry

A platform can need the kernel to do something other than what it does
everywhere else: read the PCIe configuration space in another width, map
the device windows with another memory attribute, emulate the alignment
faults that its memory takes.  Such a platform is registered: its identity
says how it is recognised and what it is called, and its rows of quirks say
which quirks it needs and the reference that says so.

The registry is generic.  A fix asks for a quirk by its bit, with
`platform_quirk_enabled(PQ_...)`, and never for a platform, so that a
correction on another system is one more platform directory and no change
to the fix.

## Layout

The framework is in `sys/dev/platform_quirks/`, and names no platform:

| File | What it holds |
|------|---------------|
| `pq_bits.h` | the quirks, their names, the safety set |
| `pq_match.h` | the identity of a platform and the matchers: the OEM fields of an ACPI table, the SMBIOS system information, the `compatible` property of the device tree |
| `pq_registry.h` | the identities and the rows of quirks, the linker sets that collect them, the lookup |
| `pq_message.h` | what looking found, the reasons and their words, the boot line |
| `pq_decide.h` | the decision, once: the state, the operations, the order of events |
| `pq_words.h`, `pq_knob.c` | the words of a knob: a knob is a setting of a domain (for example "auto", "on" or "off") that a sysctl or a loader tunable reads and writes; these files hold the value tables, the messages for a word that is refused (said on the console, with `EINVAL` for the caller) and the helper that takes the word out of a request.  The knobs of the domains are in the files of the domains |
| `pq_registry.c` | the state, the interface and the sysctls `hw.platform.*` |
| `pq_identity_acpi.c`, `pq_identity_fdt.c` | the identity of the platform, from the MCFG table or from the device tree |

`sys/sys/platform_quirks.h` is the public interface a fix includes, and
`sys/arm64/arm64/platform_quirks_machdep.c` is the part that depends on the
architecture.

Each platform is a directory of its own, `sys/arm64/<vendor of the
processor>/<processor>/`, with one file for the identity and one file for
each kind of quirk it has: `sys/arm64/ampere/altra/` is the first.  The
platform files register in two linker sets, so that nothing in the framework
lists them, and a platform is added by adding its directory and one line to
`sys/conf/files.arm64`.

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

The kernel prints one line at boot when a platform was recognised:

```
platform: <the platform>: <the quirks in effect> (<the references>)
```

A platform that has no row of quirks yet is recognised, and the line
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

`hw.platform.pcie_mappings` is the knob of the forced device mappings, and
`machdep.align_fixup` the knob of the alignment fault fixup.  Both take a
word, `auto`, `on` or `off`, never a number; where the platform needs the
quirk, `off` is refused, the value is then `auto`, because the platform
decides, and the refusal is said on the console.  Each knob has a
`_values` knob that lists the words it takes, and an `_active` knob that
says, as `on` or `off`, whether the fix is in effect.  The knobs are
described in `pcie-device-mappings.md` and in `platform_quirks(4)`.  They
belong to the memory domain, in `sys/dev/platform_quirks/domain_memory.c`
and `sys/arm64/arm64/align_fixup_sysctl.c`.

## How to add a platform

1. Make `sys/arm64/<vendor>/<processor>/`.
2. Write the identity in `<processor>_platform.c` with `PLATFORM_ENTRY()`:
   the way the platform is recognised, its name and, if it has one, the
   reference that says why it needs quirks.  The fields are compared over
   their full width: the signature is four characters, the OEM id six and
   the OEM table id eight, padded with spaces.  A shorter field never
   matches the padded header of the table, and nothing else says so; the
   tests check the widths.  A variant of a platform is not matched until it
   has been verified on hardware.
3. For each kind of quirk the platform needs, write a row in a file of its
   own, `<processor>_<domain>.c`, with `PLATFORM_QUIRK_ENTRY()`: the identity
   it is for, the quirk bits and the reference.  A row of the memory domain
   also gives the device windows of the platform, if it needs the forced
   device mappings; a row without windows has every range that is not RAM
   taken for a window.
4. Write `files.<processor>` and add one line to `sys/conf/files.arm64`:
   `include "arm64/<vendor>/<processor>/files.<processor>"`.
5. Give the quirks the platform needs to the fix that acts on them.  A fix
   asks for a quirk by its bit, with `platform_quirk_enabled()`, and never
   for a platform.  A new quirk adds one bit and one name to
   `pq_bits.h`, and a row to the table of the quirks in this document and
   in platform_quirks(4).
6. Add the tests of the platform to
   `tests/sys/platformquirks/<vendor>/<processor>/`.

The boot line gives the references of the identity and of the rows of the
platform, each once, in the order of their text and separated by `; `.

## Tests

`tests/sys/platformquirks` is a user-space ATF test and needs no hardware.
The tests of the framework link a made-up platform
(`tests/sys/platformquirks/fixtures/`) that registers like a real one, and
cover the matcher, the registration, the decision (that it is made once,
that everybody waits for it, and that it fails safe), the boot line and the
words of a knob.  The tests of a platform are in
`tests/sys/platformquirks/<vendor>/<processor>/` and link the files of the
platform from the kernel tree.

## See also

`share/man/man4/man4.aarch64/platform_quirks.4`, `pcie-ecam-32bit-reads.md`
and `pcie-device-mappings.md`.
