#!/usr/bin/env python3
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# Read-only workloads for the storage, network and USB devices of a machine, and
# the plan of them.  See pciebench-devperf(8).
#
#   devperf.py --plan [--json] [--inventory DIR]
#   devperf.py --run  [--json] [--runs N] [--inventory DIR] [--install-missing]
#
# --plan only enumerates: it reads the PCI devices, the interfaces and the
# disks, and prints what --run would do for each.  --run does it.  Exit 0, or 2
# for a wrong option.
import json
import os
import sys
import time

import devfind
import devwork
import runcmd

SCHEMA_NAME = "pciebench.devperf"
SCHEMA_VERSION = {"string": "1.0.0", "major": 1, "minor": 0, "patch": 0}
TOOL_NAME = "devperf"
DEFAULT_RUNS = 5
DEFAULT_INVENTORY = os.path.expanduser("~/git/network-inventory/hosts")
MODE_PLAN = "plan"
MODE_RUN = "run"
EXIT_USAGE = 2
USAGE = ("usage: devperf.py --plan [--json] [--inventory DIR]\n"
         "       devperf.py --run [--json] [--runs N] [--inventory DIR] "
         "[--install-missing]\n")
IPERF_PACKAGE = "iperf3"
MEASURED_KINDS = (devfind.KIND_NVME, devfind.KIND_NETWORK, devfind.KIND_USB,
                  devfind.KIND_GPU)
GPU_NOTE = "covered by the BAR and configuration measures of pciebench"


def parse_options(argv):
    opts = {"mode": None, "json": False, "runs": DEFAULT_RUNS,
            "inventory": DEFAULT_INVENTORY, "install": False}
    it = iter(argv)
    for a in it:
        if a in ("--plan", "--run"):
            opts["mode"] = a[2:]
        elif a == "--json":
            opts["json"] = True
        elif a == "--install-missing":
            opts["install"] = True
        elif a in ("--runs", "--inventory"):
            try:
                value = next(it)
                opts[a[2:]] = int(value) if a == "--runs" else value
            except (StopIteration, ValueError):
                return None
        else:
            return None
    if opts["mode"] is None or opts["runs"] < 1:
        return None
    return opts


def read_inventory(directory):
    try:
        names = sorted(n for n in os.listdir(directory)
                       if n.endswith(".yaml") and ".platform." not in n)
    except OSError:
        return []

    def read_text(name):
        with open(os.path.join(directory, name)) as f:
            return f.read()
    return devfind.inventory_hosts(read_text, names)


def base_entry(dev):
    keys = ("selector", "vendor", "device", "class", "subclass", "kind",
            "driver", "unit", "vfs_configured", "vfs_supported")
    entry = {k: dev[k] for k in keys}
    entry.update({"workloads": [], "facts": {}, "notes": [], "measures": [],
                  "raw": {}})
    return entry


def plan_nvme(dev, entry, namespaces, ids):
    controller = "%s%d" % (dev["driver"], dev["unit"])
    disks = namespaces.get(controller, [])
    entry["facts"]["namespaces"] = disks
    entry["facts"]["namespace_ids"] = {d: ids[d] for d in disks if d in ids}
    for disk in disks:
        entry["workloads"].append(
            "diskinfo -t, -i and -c on /dev/%s; dd of %d MiB from /dev/%s to "
            "/dev/null" % (disk, devwork.DD_MIB, disk))
    if not disks:
        entry["notes"].append("no namespace found under %s (camcontrol needs "
                              "root)" % controller)


def plan_network(execute, dev, entry, ifnames, hosts):
    sel = devfind.selector_text(dev["selector"])
    entry["facts"]["interfaces"] = {}
    for ifname in ifnames.get(sel, []):
        facts = devfind.read_interface(execute, ifname)
        own = [a["address"] for a in facts["addresses"]]
        peers = devfind.peers_on(facts["addresses"][0], hosts, own) \
            if facts["addresses"] else []
        facts["peers"] = peers
        entry["facts"]["interfaces"][ifname] = facts
        entry["workloads"].append(
            "link state and media of %s; iperf3 over %s (%s)" % (
                ifname, ifname, "peer candidates: " + ", ".join(peers)
                if peers and facts["status"] == devfind.ACTIVE
                else "not measured until a peer is on its link"))
    if not entry["facts"]["interfaces"]:
        entry["notes"].append("no network interface is backed by this device")


def plan_usb(execute, dev, entry):
    buses = devfind.usb_buses(execute, dev["driver"], dev["unit"])
    entry["facts"]["buses"] = buses
    for bus in buses:
        entry["workloads"].append("usbconfig -u %d list: enumeration time and "
                                  "device count" % bus)
    if not buses:
        entry["notes"].append("no usbus under %s%d" % (dev["driver"],
                                                       dev["unit"]))


def pair_candidates(entries):
    """Two ports of one NIC with link up, nothing configured and no peer."""
    groups = {}
    for e in entries:
        if e["kind"] != devfind.KIND_NETWORK:
            continue
        s = e["selector"]
        for ifname, facts in e["facts"].get("interfaces", {}).items():
            if (facts["status"] == devfind.ACTIVE and not facts["addresses"]
                    and not facts["peers"]):
                groups.setdefault((s["domain"], s["bus"], s["slot"]),
                                  []).append(ifname)
    return [sorted(v)[:2] for v in groups.values() if len(v) >= 2]


def build_plan(execute, hosts):
    namespaces = devfind.nvme_namespaces(execute)
    ids = devfind.nvme_namespace_ids(execute)
    ifnames = devfind.interfaces(execute)
    entries = []
    for dev in devfind.read_devices(execute):
        if dev["kind"] not in MEASURED_KINDS:
            continue
        entry = base_entry(dev)
        if dev["kind"] == devfind.KIND_NVME:
            plan_nvme(dev, entry, namespaces, ids)
        elif dev["kind"] == devfind.KIND_NETWORK:
            plan_network(execute, dev, entry, ifnames, hosts)
        elif dev["kind"] == devfind.KIND_USB:
            plan_usb(execute, dev, entry)
        else:
            entry["notes"].append(GPU_NOTE)
        entries.append(entry)
    return entries


def pairs_note(pairs):
    return ["iperf3 between %s and %s over two FIBs with setfib (the ports "
            "are cabled to each other: link up, no address, no peer)" % (a, b)
            for a, b in pairs]


def run_nvme(execute, e, runs):
    """The disk workloads of every namespace of one controller, by namespace."""
    for disk in e["facts"]["namespaces"]:
        nsid = e["facts"].get("namespace_ids", {}).get(disk)
        measures, raw = devwork.disk_workloads(
            execute, disk, runs, None if nsid is None else "ns%d" % nsid)
        e["measures"] += measures
        e["raw"].update({"%s %s" % (disk, k): v for k, v in raw.items()})


def run_entries(execute, entries, runs, pairs):
    """Run the workloads of every planned device; fills measures and raw."""
    for e in entries:
        if e["kind"] == devfind.KIND_NVME:
            run_nvme(execute, e, runs)
        elif e["kind"] == devfind.KIND_NETWORK:
            for ifname, facts in e["facts"]["interfaces"].items():
                measures, _, note = devwork.network_workloads(
                    execute, ifname, facts, facts["peers"], runs)
                e["measures"] += measures
                e["notes"].append("%s: %s" % (ifname, note))
        elif e["kind"] == devfind.KIND_USB:
            e["measures"] += devwork.usb_workloads(
                execute, "%s%d" % (e["driver"], e["unit"]),
                e["facts"]["buses"], runs)
    for a, b in pairs:
        measures, note = devwork.pair_run(execute, a, b, runs)
        owner = next(e for e in entries
                     if a in e["facts"].get("interfaces", {}))
        owner["measures"] += measures
        owner["notes"].append(note)


def install_missing(execute, entries):
    """pkg install iperf3 when a network workload needs it and it is absent."""
    needed = any(facts["status"] == devfind.ACTIVE and facts["peers"]
                 for e in entries
                 for facts in e["facts"].get("interfaces", {}).values())
    rc, _ = execute(["which", IPERF_PACKAGE])
    if not needed or rc == 0:
        return "present" if rc == 0 else "not needed"
    rc, text = execute(["pkg", "install", "-y", IPERF_PACKAGE])
    return "installed" if rc == 0 else "install failed: " + text.strip()[-200:]


def document(mode, entries, pairs, iperf_state):
    return {"schema": {"name": SCHEMA_NAME, "version": SCHEMA_VERSION},
            "tool": {"name": TOOL_NAME, "version": SCHEMA_VERSION},
            "mode": mode,
            "started": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
            "iperf3": iperf_state, "devices": entries,
            "pairs": [{"ports": p} for p in pairs]}


def text_plan(doc, out):
    out.write("devperf %s (iperf3: %s)\n" % (doc["mode"], doc["iperf3"]))
    for e in doc["devices"]:
        s = devfind.selector_text(e["selector"])
        extra = ""
        if e["vfs_supported"]:
            extra = "  SR-IOV: %d VFs configured of %d" % (
                e["vfs_configured"], e["vfs_supported"])
        out.write("%s %04x:%04x %s %s%d%s\n" % (
            s, e["vendor"], e["device"], e["kind"], e["driver"], e["unit"],
            extra))
        for w in e["workloads"] + e["notes"]:
            out.write("    %s\n" % w)
        for m in e["measures"]:
            value = ("%.6g %s (range %.3g)" % (m["median"], m["unit"],
                                              m["spread"])
                     if m["available"] else "not measured: " + m["reason"])
            out.write("    %-52s %s\n" % (m["id"], value))
    for note in pairs_note([p["ports"] for p in doc["pairs"]]):
        out.write("pair: %s\n" % note)
    out.write("console: %s\n" % doc["console"]["workloads"][0])
    for m in doc["console"]["measures"]:
        value = ("%.6g %s (range %.3g)" % (m["median"], m["unit"],
                                          m["spread"])
                 if m["available"] else "not measured: " + m["reason"])
        out.write("    %-52s %s\n" % (m["id"], value))


def console_entry(execute, run, clock, exists):
    """The scroll of the console: planned always, measured with --run."""
    measures = (devwork.console_workload(execute, clock, exists)
                if run else [])
    return {"workloads": [devwork.CONSOLE_PLAN], "measures": measures}


def main(argv, execute=runcmd.execute, out=sys.stdout,
         clock=time.monotonic, exists=os.path.exists):
    opts = parse_options(argv)
    if opts is None:
        sys.stderr.write(USAGE)
        return EXIT_USAGE
    entries = build_plan(execute, read_inventory(opts["inventory"]))
    pairs = pair_candidates(entries)
    rc, _ = execute(["which", IPERF_PACKAGE])
    state = "present" if rc == 0 else "absent"
    if opts["mode"] == MODE_RUN:
        if opts["install"]:
            state = install_missing(execute, entries)
        run_entries(execute, entries, opts["runs"], pairs)
    doc = document(opts["mode"], entries, pairs, state)
    doc["console"] = console_entry(execute, opts["mode"] == MODE_RUN, clock,
                                   exists)
    if opts["json"]:
        json.dump(doc, out)
        out.write("\n")
    else:
        text_plan(doc, out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
