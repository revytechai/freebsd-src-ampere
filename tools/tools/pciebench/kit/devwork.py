#!/usr/bin/env python3
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# The workloads devperf runs against one device, and the parsers of what they
# print.  Every workload only reads: diskinfo without -w, dd from a disk to
# /dev/null, ifconfig, iperf3 (network traffic), usbconfig list.  A workload
# returns measures in the shape of the pciebench result (median, range, one
# value per run), or says why it measured nothing.  The commands are run
# through the function the caller passes.
import json
import os
import re
import statistics
import time

import devfind

ROLE_PROBE = "probe"
UNIT_GBIT = "Gbit/s"
HIGHER = "higher_is_better"
LOWER = "lower_is_better"
NEUTRAL = "neutral"
REASON_NOT_MEASURED = "not measured"
REASON_ERROR = "error"
# What dd reads: a block size and a count, so a fixed size of the disk.
DD_BLOCK = "1m"
DD_MIB = 2048
BYTES_PER_MIB = 1024 * 1024
BITS_PER_GIGABIT = 1e9
KIBIBYTES_PER_MEGABYTE = 1000.0
IPERF_SECONDS = 10
SSH_OPTIONS = ["-o", "BatchMode=yes", "-o", "ConnectTimeout=5"]
RAW_LIMIT = 4000
EXIT_OK = 0

TRANSFER_LINE = re.compile(
    r"^\s*(outside|middle|inside):\s+\d+\s+kbytes in\s+[\d.]+\s+sec\s*=\s*"
    r"(\d+)\s+(MB/s|kbytes/sec)", re.M)
SEEK_LINE = re.compile(
    r"^\s*([A-Za-z][A-Za-z ]*?):\s+\d+\s+iter in\s+[\d.]+\s+sec\s*=\s*"
    r"([\d.]+)\s+msec", re.M)
OVERHEAD_LINE = re.compile(
    r"calculated command overhead\s*=\s*(-?[\d.]+)\s+msec/sector")
DD_RATE = re.compile(r"\((\d+) bytes/sec\)")


def slug(text):
    return re.sub(r"[^a-z0-9]+", "_", text.lower()).strip("_")


def measure(mid, title, unit, direction, values, role=ROLE_PROBE):
    """One measure over the runs, as the pciebench result has it."""
    med = statistics.median(values)
    return {"id": mid, "title": title, "role": role, "available": True,
            "unit": unit, "direction": direction, "median": med,
            "min": min(values), "max": max(values),
            "spread": max(values) - min(values), "values": list(values)}


def unavailable(mid, title, reason, code=REASON_NOT_MEASURED, role=ROLE_PROBE):
    return {"id": mid, "title": title, "role": role, "available": False,
            "reason_code": code, "reason": reason}


def collect(mid, title, unit, direction, runs):
    """A measure from a list of per-run values (None for a run with none)."""
    values = [v for v in runs if v is not None]
    if not values:
        return unavailable(mid, title, "no run gave a value", REASON_ERROR)
    return measure(mid, title, unit, direction, values)


def run_each(execute, cmd, runs, parse):
    """Run cmd runs times; (list of parse(output) results, first raw output)."""
    results, raw = [], ""
    for i in range(runs):
        rc, text = execute(cmd)
        if i == 0:
            raw = text[:RAW_LIMIT]
        results.append(parse(text) if rc == EXIT_OK else {})
    return results, raw


def series(results, key):
    return [r.get(key) for r in results]


def parse_diskinfo_t(text):
    out = {}
    for name, value, unit in TRANSFER_LINE.findall(text):
        rate = float(value)
        out["transfer_" + name] = (rate / KIBIBYTES_PER_MEGABYTE
                                   if unit == "kbytes/sec" else rate)
    for name, msec in SEEK_LINE.findall(text):
        out["seek_" + slug(name)] = float(msec)
    return out


def parse_diskinfo_i(text):
    out = {}
    for line in text.splitlines():
        label, _, rest = line.partition(":")
        n = devfind.number_before(rest.lower(), "iops")
        if n is not None:
            out["iops_" + slug(label)] = float(n)
    return out


def parse_diskinfo_c(text):
    m = OVERHEAD_LINE.search(text)
    return {"command_overhead": float(m.group(1))} if m else {}


def parse_dd(text):
    m = DD_RATE.search(text)
    return {"read": int(m.group(1)) / BYTES_PER_MIB} if m else {}


def keyed(prefix, results, unit_of, direction_of):
    """Measures for every key that any run of a parser gave."""
    keys = sorted({k for r in results for k in r})
    return [collect("%s.%s" % (prefix, k), "%s %s" % (prefix, k),
                    unit_of(k), direction_of(k), series(results, k))
            for k in keys]


def diskinfo_unit(key):
    if key.startswith("transfer_"):
        return "MB/s", HIGHER
    if key.startswith("iops_"):
        return "iops", HIGHER
    return "msec", LOWER


def disk_workloads(execute, disk, runs, label=None):
    """(measures, raw output by command) of the read-only workloads of one disk.

    The measures are named by label, the namespace of the controller ("ns1"),
    so that the same disk has the same ids after the kernel numbers the disks
    another way; without one the name of the disk is the label.
    """
    label = label or disk
    path = "/dev/" + disk
    measures, raw = [], {}
    plan = (("diskinfo -t", ["diskinfo", "-t", path], parse_diskinfo_t),
            ("diskinfo -i", ["diskinfo", "-i", path], parse_diskinfo_i),
            ("diskinfo -c", ["diskinfo", "-c", path], parse_diskinfo_c))
    for name, cmd, parse in plan:
        results, raw[name] = run_each(execute, cmd, runs, parse)
        got = keyed("nvme.%s" % label, results,
                    lambda k: diskinfo_unit(k)[0], lambda k: diskinfo_unit(k)[1])
        measures += got or [unavailable("nvme.%s.%s" % (label, slug(name)),
                                        name, "the output of %s had no values "
                                        "this tool knows" % name, REASON_ERROR)]
    dd = ["dd", "if=" + path, "of=/dev/null", "bs=" + DD_BLOCK,
          "count=%d" % DD_MIB]
    results, raw["dd"] = run_each(execute, dd, runs, parse_dd)
    measures.append(collect("nvme.%s.sequential_read" % label,
                            "Sequential read of %d MiB, %s" % (DD_MIB, disk),
                            "MiB/s", HIGHER, series(results, "read")))
    return measures, raw


def parse_iperf(text):
    """Gbit/s received, from `iperf3 -J`, or None."""
    try:
        doc = json.loads(text)
        return doc["end"]["sum_received"]["bits_per_second"] / BITS_PER_GIGABIT
    except (ValueError, KeyError, TypeError):
        return None


def peer_ready(execute, peer):
    """Can the peer be reached and does it have iperf3?"""
    rc, _ = execute(["ssh"] + SSH_OPTIONS + [peer, "iperf3", "--version"])
    return rc == EXIT_OK


def iperf_run(execute, peer, local, reverse):
    """One iperf3 run against a one-shot server the peer starts; Gbit/s or None."""
    rc, _ = execute(["ssh"] + SSH_OPTIONS + [peer, "iperf3", "-s", "-1", "-D"])
    if rc != EXIT_OK:
        return None
    cmd = ["iperf3", "-c", peer, "-B", local, "-t", str(IPERF_SECONDS), "-J"]
    if reverse:
        cmd.append("-R")
    rc, text = execute(cmd)
    return parse_iperf(text) if rc == EXIT_OK else None


def network_workloads(execute, ifname, facts, peers, runs):
    """(measures, peer used or None, note) for the throughput of one interface."""
    send, receive = ("network.%s.tcp_send" % ifname,
                     "network.%s.tcp_receive" % ifname)
    titles = ("TCP send to the peer, " + ifname,
              "TCP receive from the peer, " + ifname)

    def none(reason):
        return [unavailable(send, titles[0], reason),
                unavailable(receive, titles[1], reason)], None, reason

    if facts["status"] != devfind.ACTIVE:
        return none("link is %s" % facts["status"])
    if not facts["addresses"]:
        return none("the interface has no IPv4 address")
    if not peers:
        return none("no host of the inventory is on the link of %s/%d" % (
            facts["addresses"][0]["address"], facts["addresses"][0]["prefix"]))
    ready = [p for p in peers if peer_ready(execute, p)]
    if not ready:
        return none("no peer of %s can be reached over ssh with iperf3: %s" % (
            ifname, ", ".join(peers)))
    peer, local = ready[0], facts["addresses"][0]["address"]
    sends = [iperf_run(execute, peer, local, False) for _ in range(runs)]
    receives = [iperf_run(execute, peer, local, True) for _ in range(runs)]
    return [collect(send, titles[0], UNIT_GBIT, HIGHER, sends),
            collect(receive, titles[1], UNIT_GBIT, HIGHER, receives)], peer, \
        "measured against %s over ssh (one-shot iperf3 server)" % peer


def usb_workloads(execute, driver_unit, buses, runs):
    """Enumeration time and device count of the buses under one host controller."""
    measures = []
    for bus in buses:
        times, counts = [], []
        for _ in range(runs):
            t0 = time.monotonic()
            rc, text = execute(["usbconfig", "-u", str(bus), "list"])
            elapsed = (time.monotonic() - t0) * 1000.0
            if rc == EXIT_OK:
                times.append(elapsed)
                counts.append(float(len(re.findall(r"^ugen\d+\.\d+:", text,
                                                    re.M))))
        measures.append(collect("usb.usbus%d.enumerate_time" % bus,
                                "usbconfig list time, usbus%d" % bus, "ms",
                                LOWER, times or [None]))
        measures.append(collect("usb.usbus%d.device_count" % bus,
                                "USB devices, usbus%d" % bus, "count",
                                NEUTRAL, counts or [None]))
    if not buses:
        measures.append(unavailable("usb.%s.enumerate_time" % driver_unit,
                                    "USB enumeration", "no usbus under it"))
    return measures


# The two ports of one NIC cabled to each other: addresses on a private
# network, one port in each of two FIBs, a server in one and a client in the
# other, so that the traffic leaves by one port and arrives on the other.
PAIR_NETWORK = "10.254.0"
PAIR_PREFIX = 30
PAIR_FIBS = (1, 2)
FIBS_NEEDED = 3


def pair_commands(port_a, port_b):
    """(setup, teardown) commands for a pair test; the test runs between."""
    addr = ["%s.%d" % (PAIR_NETWORK, 1), "%s.%d" % (PAIR_NETWORK, 2)]
    setup, teardown = [], []
    for port, fib, a in zip((port_a, port_b), PAIR_FIBS, addr):
        setup += [["ifconfig", port, "fib", str(fib)],
                  ["ifconfig", port, "inet", "%s/%d" % (a, PAIR_PREFIX)]]
        teardown += [["ifconfig", port, "inet", a, "-alias"],
                     ["ifconfig", port, "fib", "0"]]
    return setup, teardown, addr


def pair_run(execute, port_a, port_b, runs):
    """Gbit/s of iperf3 between two ports; (measures, note)."""
    send = "network.%s.%s.pair_tcp" % (port_a, port_b)
    title = "TCP between the ports %s and %s" % (port_a, port_b)
    rc, text = execute(["sysctl", "-n", "net.fibs"])
    fibs = int(text) if rc == EXIT_OK and text.strip().isdigit() else 0
    if fibs < FIBS_NEEDED:
        reason = "net.fibs is %d, the test needs %d" % (fibs, FIBS_NEEDED)
        return [unavailable(send, title, reason)], reason
    setup, teardown, addr = pair_commands(port_a, port_b)
    values = []
    try:
        for cmd in setup:
            execute(cmd)
        for _ in range(runs):
            execute(["setfib", str(PAIR_FIBS[1]), "iperf3", "-s", "-1", "-D",
                     "-B", addr[1]])
            rc, text = execute(["setfib", str(PAIR_FIBS[0]), "iperf3", "-c",
                                addr[1], "-B", addr[0], "-t",
                                str(IPERF_SECONDS), "-J"])
            values.append(parse_iperf(text) if rc == EXIT_OK else None)
    finally:
        for cmd in teardown:
            execute(cmd)
    return [collect(send, title, UNIT_GBIT, HIGHER, values)], \
        "between %s and %s with setfib" % (port_a, port_b)


# The scroll of the console: the vt console, text written to its first
# terminal.  It is a write to the console, not to a device register.
CONSOLE_DEVICE = "/dev/ttyv0"
CONSOLE_VTY_SYSCTL = "kern.vty"
CONSOLE_VTY_VT = "vt"
CONSOLE_LINES = 20000  # literal: the named count of lines of the workload
CONSOLE_RUNS = 3  # literal: the named number of runs of the workload
CONSOLE_ID = "console.scroll_lines_per_s"
CONSOLE_TITLE = "Console scroll rate"
CONSOLE_UNIT = "lines/s"
CONSOLE_COMMAND = ["sh", "-c", "seq 1 %d > %s" % (CONSOLE_LINES, CONSOLE_DEVICE)]
CONSOLE_PLAN = ("seq 1 %d > %s, %d times: lines scrolled per second on the vt "
                "console (a write to the console, not to a device "
                "register)" % (CONSOLE_LINES, CONSOLE_DEVICE, CONSOLE_RUNS))


def scroll_rate(lines, seconds):
    """Lines per second, or None for a clock that did not advance."""
    return lines / seconds if seconds > 0 else None


def console_unavailable(reason):
    return [unavailable(CONSOLE_ID, CONSOLE_TITLE, reason)]


def console_workload(execute, clock=time.monotonic, exists=os.path.exists):
    """The scroll rate of the vt console over CONSOLE_RUNS runs, or why not."""
    rc, text = execute(["sysctl", "-n", CONSOLE_VTY_SYSCTL])
    vty = text.strip() if rc == EXIT_OK else None
    if vty != CONSOLE_VTY_VT:
        return console_unavailable(
            "%s is %s, not the vt console" % (CONSOLE_VTY_SYSCTL,
                                              vty or "not readable"))
    if not exists(CONSOLE_DEVICE):
        return console_unavailable("%s does not exist" % CONSOLE_DEVICE)
    rates = []
    for _ in range(CONSOLE_RUNS):
        start = clock()
        rc, _ = execute(CONSOLE_COMMAND)
        end = clock()
        rates.append(scroll_rate(CONSOLE_LINES, end - start)
                     if rc == EXIT_OK else None)
    return [collect(CONSOLE_ID, CONSOLE_TITLE, CONSOLE_UNIT, HIGHER, rates)]
