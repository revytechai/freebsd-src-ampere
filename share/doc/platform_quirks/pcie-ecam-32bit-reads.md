<!--
SPDX-License-Identifier: BSD-2-Clause

Copyright (c) 2026 REVYTECH, Inc.
Copyright (c) 2026 Mark LaPointe
-->

# 32-bit PCIe configuration space reads

On some platforms a PCIe configuration space read narrower than 32 bits
returns wrong data.  A device behind a PCIe switch then reads as device
0, class 0, and is never attached.

The platform quirk registry holds the platforms the kernel knows, and
the quirks they need; it is described in `platform_quirks.md`.

## Affected systems

The Ampere Altra is a platform the registry knows that needs this.  Its
ACPI MCFG table has the OEM id `Ampere` and the OEM table id `Altra`,
and the registry matches it over the full width of those fields.

## The symptom

A device behind a PCIe switch is not attached, and does not show up in
the output of `pciconf -l`: the device behind the switch is read as
device 0, class 0, that is, as all zeros.

## How to check that the quirk is on

With `bootverbose` set, the kernel prints, when the host bridge
attaches:

```
narrow PCIe configuration reads are done as aligned 32-bit reads (platform quirk)
```

Without `bootverbose` nothing is printed: the quirk is how the platform
works, not a fault.

`sysctl hw.platform.quirks` shows the quirks of the platform that are in
effect, and `pcie_ecam_32bit_reads` is the one this quirk is.  That
sysctl works without a reboot.

## If the line is missing

The quirk is on when the registry matched the platform.  To see what the
registry had to match, read the OEM fields of the MCFG table:

```
acpidump -t MCFG
```

The OEM id and the OEM table id it prints are the ones the registry
compares, over their full width: `Ampere` and `Altra` for the Ampere
Altra.  `sysctl hw.platform.name` and `sysctl hw.platform.reason` say
whether the registry matched the platform at all, and why not when it did
not.

## What this changes

`sys/dev/pci/pci_host_generic*` gains a quirk, `PCIE_ECAM_32BIT_READ_QUIRK`.
With it set, every 8-, 16- and 32-bit configuration read is done as an
aligned 32-bit read of the ECAM window and the byte lane is extracted.
The writes of every width work and are left alone.

The driver does not choose the quirk.  The platform quirk registry turns
it on for the platforms that need it, and the driver asks the registry
for the quirk `pcie_ecam_32bit_reads`, by its bit.  A platform that
needs the same quirk is one more platform directory, and no change to
the driver.  The Ampere Altra asks for it in
`sys/arm64/ampere/altra/altra_pcie_host.c`.

The registry decides the quirks of the platform before the root bus is
configured, so the decision is made by the time the host bridge
attaches.  The generic host bridge asks the registry at attach, on ACPI and
device-tree boots alike.

## Tests

`tests/sys/pci/pci_host_generic_quirks_test.c` covers the byte-lane
extraction, the table of the host bridges the driver knows, and the read
path with and without the quirk.
`tests/sys/platformquirks/matcher_test.c` covers the platforms the
registry knows, the Ampere Altra among them.
They are user-space ATF tests and need no hardware:

```
kyua test -k tests/sys/pci/Kyuafile
kyua test -k tests/sys/platformquirks/Kyuafile
```

## See also

`platform_quirks.md` and
`share/man/man4/man4.aarch64/platform_quirks.4`.
