#!/usr/bin/env python3
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# What devperf measures, found on the running system and nowhere else: the PCI
# devices and the class each one is, the namespaces behind an NVMe controller,
# the network interface behind a PCI function, the USB bus behind a host
# controller, and the peers an inventory lists on a link.  Every address is
# read from the live system; none is written down here.  The commands are run
# through the function the caller passes, so that a test can answer for them.
import re

# PCI class codes (the byte after the 0x of pciconf's class, then the subclass).
CLASS_STORAGE = 0x01
SUBCLASS_NVME = 0x08
CLASS_NETWORK = 0x02
CLASS_DISPLAY = 0x03
CLASS_SERIAL_BUS = 0x0c
SUBCLASS_USB = 0x03

# What a device is, for the workloads that apply to it.
KIND_NVME = "nvme"
KIND_NETWORK = "network"
KIND_USB = "usb"
KIND_GPU = "gpu"
KIND_OTHER = "other"

DRIVER_NONE = "none"
SELECTOR_PREFIX = "pci"
ACTIVE = "active"
LEVELS_UP = 4

PCICONF_LINE = re.compile(
    r"^(?P<name>\S+?)(?P<unit>\d+)@pci(?P<domain>\d+):(?P<bus>\d+):"
    r"(?P<slot>\d+):(?P<function>\d+):\s+class=0x(?P<class>[0-9a-f]{6})"
    r".*vendor=0x(?P<vendor>[0-9a-f]{4}) device=0x(?P<device>[0-9a-f]{4})")
SRIOV_LINE = re.compile(r"SR-IOV\s+\d+\s+VFs configured out of (\d+) supported")
DBSF = re.compile(r"dbsf=pci(\d+):(\d+):(\d+):(\d+)")
SCBUS_LINE = re.compile(r"^scbus\d+ on (\S+?) bus \d+:")
CAM_DEVICE = re.compile(r"\(([^)]*)\)\s*$")
IPV4_ADDR = re.compile(r"inet (\d+\.\d+\.\d+\.\d+) netmask (\S+)")
INVENTORY_ADDR = re.compile(r"(\d+\.\d+\.\d+\.\d+)(?:/(\d+))?")
INVENTORY_NAME = re.compile(r'^hostname:\s*"?([A-Za-z0-9.-]+)"?')
INVENTORY_DNS = re.compile(r"^dns:\s*\{A:\s*(\d+\.\d+\.\d+\.\d+)")
INVENTORY_IFACE_ADDR = re.compile(r'^ {4}ipv4:\s*"?(\d+\.\d+\.\d+\.\d+)')


def number_before(text, word):
    """The whole number just before the first word of text, or None."""
    tokens = text.split()
    if word not in tokens or tokens.index(word) == 0:
        return None
    before = tokens[tokens.index(word) - 1]
    return int(before) if before.isdigit() else None


def selector_of(parts):
    return {"domain": int(parts["domain"]), "bus": int(parts["bus"]),
            "slot": int(parts["slot"]), "function": int(parts["function"])}


def selector_text(sel):
    return "%s%d:%d:%d:%d" % (SELECTOR_PREFIX, sel["domain"], sel["bus"],
                              sel["slot"], sel["function"])


def classify(klass, subclass):
    if klass == CLASS_STORAGE and subclass == SUBCLASS_NVME:
        return KIND_NVME
    if klass == CLASS_NETWORK:
        return KIND_NETWORK
    if klass == CLASS_SERIAL_BUS and subclass == SUBCLASS_USB:
        return KIND_USB
    if klass == CLASS_DISPLAY:
        return KIND_GPU
    return KIND_OTHER


def parse_pciconf(text):
    """The devices of `pciconf -l`; the capabilities of -lc are read too."""
    devices = []
    for line in text.splitlines():
        m = PCICONF_LINE.match(line)
        if m:
            code = int(m.group("class"), 16)
            klass, subclass = code >> 16, (code >> 8) & 0xff
            devices.append({
                "driver": m.group("name"), "unit": int(m.group("unit")),
                "selector": selector_of(m), "vendor": int(m.group("vendor"), 16),
                "device": int(m.group("device"), 16), "class": klass,
                "subclass": subclass, "kind": classify(klass, subclass),
                "vfs_configured": 0, "vfs_supported": 0})
        elif devices:
            sr = SRIOV_LINE.search(line)
            if sr:
                devices[-1]["vfs_supported"] = int(sr.group(1))
                devices[-1]["vfs_configured"] = number_before(line, "VFs") or 0
    return devices


def read_devices(execute):
    rc, text = execute(["pciconf", "-lc"])
    return parse_pciconf(text) if rc == 0 else []


def split_unit(name):
    """("mlx5_core", 0) for "mlx5_core0"; None when there is no unit number."""
    base = name.rstrip("0123456789")
    if not base or base == name:
        return None
    return base, int(name[len(base):])


def location_of(execute, name, unit, depth=LEVELS_UP):
    """The selector of the PCI function behind a device named name+unit, or None."""
    if depth == 0:
        return None
    rc, text = execute(["sysctl", "-n", "dev.%s.%d.%%location" % (name, unit)])
    m = DBSF.search(text) if rc == 0 else None
    if m:
        return {"domain": int(m.group(1)), "bus": int(m.group(2)),
                "slot": int(m.group(3)), "function": int(m.group(4))}
    rc, text = execute(["sysctl", "-n", "dev.%s.%d.%%parent" % (name, unit)])
    parent = split_unit(text.strip()) if rc == 0 else None
    if parent is None:
        return None
    return location_of(execute, parent[0], parent[1], depth - 1)


def interfaces(execute):
    """{selector text: interface name} for every interface backed by a PCI function."""
    rc, text = execute(["ifconfig", "-l"])
    out = {}
    for ifname in text.split() if rc == 0 else []:
        split = split_unit(ifname)
        sel = location_of(execute, split[0], split[1]) if split else None
        if sel is not None:
            out.setdefault(selector_text(sel), []).append(ifname)
    return out


def parse_ifconfig(text):
    """The link state, media and IPv4 addresses (with prefix length) of an interface."""
    status = re.search(r"status:\s*(.+)", text)
    media = re.search(r"media:\s*(.+)", text)
    addrs = []
    for addr, mask in IPV4_ADDR.findall(text):
        bits = bin(int(mask, 16)).count("1") if mask.startswith("0x") else \
            sum(bin(int(o)).count("1") for o in mask.split("."))
        addrs.append({"address": addr, "prefix": bits})
    return {"status": status.group(1).strip() if status else "unknown",
            "media": media.group(1).strip() if media else "unknown",
            "addresses": addrs}


def read_interface(execute, ifname):
    rc, text = execute(["ifconfig", ifname])
    return parse_ifconfig(text) if rc == 0 else parse_ifconfig("")


def nvme_namespaces(execute):
    """{controller name: [disk names]} from camcontrol's bus listing."""
    rc, text = execute(["camcontrol", "devlist", "-v"])
    out, bus = {}, None
    for line in text.splitlines() if rc == 0 else []:
        scbus = SCBUS_LINE.match(line)
        if scbus:
            bus = scbus.group(1)
            continue
        names = CAM_DEVICE.search(line)
        if bus and names:
            for name in names.group(1).split(","):
                if re.match(r"^n?da\d+$", name):
                    out.setdefault(bus, []).append(name)
    return out


LUN_AT = re.compile(r"\blun (\d+)\b")


def nvme_namespace_ids(execute):
    """{disk name: namespace id}: the lun that camcontrol shows for the disk.

    A disk is named by the order the kernel found the controllers in, which can
    change from one boot to the next; the namespace of a controller does not.
    """
    rc, text = execute(["camcontrol", "devlist", "-v"])
    out = {}
    for line in text.splitlines() if rc == 0 else []:
        names, lun = CAM_DEVICE.search(line), LUN_AT.search(line)
        if names and lun:
            for name in names.group(1).split(","):
                if re.match(r"^n?da\d+$", name):
                    out[name] = int(lun.group(1))
    return out


USBUS_AT = re.compile(r"at usbus(\d+)")


def usb_buses(execute, driver, unit):
    """The usbus numbers whose parent is the host controller driver+unit."""
    rc, text = execute(["usbconfig", "list"])
    buses = sorted({int(n) for n in USBUS_AT.findall(text)}) if rc == 0 else []
    return [n for n in buses if execute(
        ["sysctl", "-n", "dev.usbus.%d.%%parent" % n])[1].strip() ==
        "%s%d" % (driver, unit)]


def address_in(address, prefix, other):
    """Is other in the network of address/prefix?"""
    def number(a):
        p = [int(x) for x in a.split(".")]
        return (p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]
    mask = (0xffffffff << (32 - prefix)) & 0xffffffff
    return number(address) & mask == number(other) & mask


def inventory_section(line, in_ifaces):
    """Are we inside the interfaces block after this line?"""
    if not line:
        return in_ifaces
    return line.startswith("interfaces:") or (in_ifaces and
                                              line.startswith(" "))


def inventory_host(text):
    """(host name or None, addresses) of one host file: its own, not its jails'."""
    host, addrs, in_ifaces = None, [], False
    for line in text.splitlines():
        m = INVENTORY_NAME.match(line)
        host = host or (m.group(1) if m else None)
        in_ifaces = inventory_section(line, in_ifaces)
        iface = INVENTORY_IFACE_ADDR.match(line) if in_ifaces else None
        for hit in (INVENTORY_DNS.match(line), iface):
            if hit and hit.group(1) not in addrs:
                addrs.append(hit.group(1))
    return host, addrs


def inventory_hosts(read_text, names):
    """[(host name, [addresses])] of the host files of an inventory."""
    found = [inventory_host(read_text(n)) for n in names]
    return [(host, addrs) for host, addrs in found if host and addrs]


def peers_on(link, hosts, own_addresses):
    """The hosts with an address in the network of link (address and prefix)."""
    out = []
    for host, addrs in hosts:
        if any(address_in(link["address"], link["prefix"], a) and
               a not in own_addresses for a in addrs):
            out.append(host)
    return sorted(out)
