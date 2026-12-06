<!--
SPDX-License-Identifier: BSD-2-Clause

Copyright (c) 2026 REVYTECH, Inc.
Copyright (c) 2026 Mark LaPointe
-->

# Forced device mappings and the alignment fault fixup

On some platforms the PCIe root complex can generate wrong addresses for
CPU writes with a discontiguous set of byte enables, which Normal
(write-combining) mappings produce.  A write to a device window can then
go to the wrong address.

## Affected systems

The Ampere Altra is a platform the registry knows that needs this.  Its
ACPI MCFG table has the OEM id `Ampere` and the OEM table id `Altra`,
and the registry matches it over the full width of those fields.

## What this changes

- LinuxKPI maps write-combining and uncached kernel mappings that fall
  inside the device windows (`ioremap*()`, `io_mapping_init_wc()`) as
  Device-nGnRE instead of Normal non-cacheable.  A write-combining request
  is Normal non-cacheable wherever the workaround is in effect, because the
  address of the mapping is not known where the request is made; inside a
  device window the kernel mapping is Device-nGnRE.  On arm64 a
  write-combining request is a write-through request, so a request for
  write-through is treated the same way.
  Inside a device window a user mapping, including `io_mapping_map_user()`
  of such a mapping, is not converted to Device: if it is asked for
  write-combining or Device it is made Normal non-cacheable, never Device,
  so a program does not get a `SIGBUS`; outside the windows the attribute
  it asked for is kept.
  `vmap_pfn()` pages are not converted to Device either: a write-combining
  request is Normal non-cacheable, any other attribute is left as asked for.
  The erratum is therefore not worked around for them: a program, or a
  `vmap_pfn()` of BAR pages, that writes with discontiguous byte enables is
  exposed to it, and there is no user-mode workaround.
- `memcpy_toio()`, `memcpy_fromio()` and `memset_io()` use aligned accesses
  only.
- The arm64 kernel emulates alignment faults taken on Device memory, so a
  driver's unaligned load or store to a BAR does not panic the kernel.

The device windows belong to the memory row of the platform in the registry: for
the Ampere Altra they are the first 2 GiB of the physical address space
without any range that is RAM, and the windows at `0x200000000000` and
`0x600000000000`.  A platform whose device windows are elsewhere is one
more memory row with its own windows, and no change to the mappings.  A platform
that could not be told apart, or whose row has no windows, has every range
that is not RAM taken for a window.

The quirks of the platform are decided by the platform quirk registry, once,
before the first mapping can be made.  The registry is described in
`platform_quirks.md`.

## Controls

`hw.platform.pcie_mappings` is the knob of the forced device mappings.  It
is a word, not a number:

| Value  | Meaning                                                       |
|--------|---------------------------------------------------------------|
| `auto` | the default: on where the platform needs the forced mappings |
| `off`  | off; refused where the platform needs the forced mappings     |
| `on`   | forced on, whether the platform needs them or not             |

Where the platform needs the forced mappings, `off` is refused: the value
is then `auto`, because the platform decides, and the refusal is said on
the console.

The loader tunable of the same name, set in `/boot/loader.conf` as
`hw.platform.pcie_mappings="auto"`, is read once by the kernel, at boot
and before any device attaches.  Changing it needs a reboot: the
mappings that were made keep the attribute they have.  A write to the
sysctl at run time fails with "Operation not permitted", which is not a
privilege problem: the sysctl is read-only at run time.  A word that is not
one of the three is rejected with `EINVAL`, and the message says which word
was asked for and which words are accepted.
`hw.platform.pcie_mappings_values` lists the accepted values, and
`hw.platform.pcie_mappings_active` is `on` while the device mappings of
the platform are forced, and `off` while they are not.

`machdep.align_fixup` is the knob of the alignment fault fixup, with the
same three words.  The fixup is required where the platform needs it, and
where the forced device mappings are in effect: an unaligned access to
Device memory would panic the kernel.  Writing `off` to it is refused with
`EBUSY` while it is required, and the reason is printed on the console; a
loader tunable of `off` is accepted before the platform is known, and is
overridden at boot, and the override is said on the console.  A fixup that
is only asked for, and that nothing requires, can be turned off again.
`machdep.align_fixup_values` lists the accepted values,
`machdep.align_fixup_active` is `on` while the fixup is on, `off` while it
is not, and
`machdep.align_fixup_count` counts the accesses that were emulated.

The state of the quirks does not change under a driver that has already
mapped: the decision is made before any device attaches, and a mapping
that asks before the platform is known takes the safe answer, which is
remembered.

Every driver that maps through the LinuxKPI is affected: the DRM drivers,
and the InfiniBand and RoCE drivers (mlx5, mlx4, irdma, bnxt_re, iw_cxgbe,
qlnxr) whose `pgprot_writecombine()` mappings become Normal non-cacheable.
A driver that maps with `bus_space` or `pmap_mapdev_attr()` directly is
not.  See `linuxkpi(4)` and `align_fixup(4)`.

## Tests

`tests/sys/linuxkpi`, `tests/sys/alignfixup` and
`tests/sys/platformquirks` are user-space ATF tests and need no hardware.
They cover the memory attribute policy (the kernel's own mappings, a
program's mappings and the pages of `vmap_pfn()`), the knobs and the words
they take, the coupling of the alignment fault fixup with the forced
mappings, the emulation of the alignment faults themselves, and the
decision about the quirks of the platform: undecided at first, decided
once by the first caller (also with several CPUs), never through ACPI on a
device tree boot, and the same afterwards under a driver that has already
mapped.

## See also

`platform_quirks.md`, `pcie-ecam-32bit-reads.md`,
`share/man/man4/man4.aarch64/platform_quirks.4` and
`share/man/man4/man4.aarch64/align_fixup.4`.
