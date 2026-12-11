#!/usr/bin/env python3
# The performance run of a test boot: pciebench, then the kernel probe, with the
# results written as files to a directory (#2624).
#
#   run_perf.py RESULTS-DIR [--label L] [--pciebench PATH] [--kmod PATH]
#               [--runs N] [--kmod-runs N] [--span BYTES] [--no-kmod]
#               [--no-unaligned] [--devperf PATH] [--devperf-runs N]
#               [--inventory DIR] [--writes] [--barcompat PATH] [--no-compat]
#
# It never writes to a device unless --writes is given: pciebench reads, and the
# kernel probe reads; the only sysctls it writes are the inputs of the probe,
# debug.pciebench.*.  With --writes it also allows the write tests (pciebench
# --allow-write for every display BAR it probes, and the probe's allow_write):
# a pattern is written into the last window of those BARs and read back, through
# Device mappings only and never in the runs with the range kept (a store through
# a Normal mapping is the case of the erratum), see pciebench(8), WRITES.  On a kernel that has kept ranges the probe runs twice,
# without and with the range of the BAR kept, and the tool runs once more inside
# the kept ranges (the probe holds them), saved as pciebench-kept.json.  The
# sysctl vm.pmap.kernel_maps is saved as kernel_maps.txt.  Every
# file is written whole and renamed into place, so that a panic in the last
# step leaves the earlier results on disk.  The unaligned loop, the one that
# exercises the alignment emulation of a kernel that has it, runs last for that
# reason.  After pciebench the compatibility suite runs on every boot
# (barcompat --json, with --allow-write for the probed BARs under --writes),
# saved as compat.json; --no-compat leaves it out.  The directory holds
# meta.json, devices.json, pciebench.json, compat.json, kmod.json,
# summary.txt (the text summary), status.json and, at the end, the file "done"
# ("ok" or "failed").  Exit 0 if
# every step worked, 1 if one failed, 2 for a wrong option.
import io
import json
import os
import sys
import time

import compare
import runcmd

RUNNER_VERSION = {"string": "1.0.0", "major": 1, "minor": 0, "patch": 0}
KMOD_SCHEMA = "pciebench.kmod-result"
MODULE_NAME = "pciebench_kmod"
SYSCTL_PREFIX = "debug.pciebench"
# The node of the Device mappings of PCIe windows: the platform-independent
# layer has hw.pci.device_mappings, the older arm64 one machdep.pcie_device_mappings.
SERIES_NODES = ("hw.pci.device_mappings", "machdep.pcie_device_mappings")
SERIES_KNOBS = ("enable", "ecam_read")
BRIDGE_SYSCTL = "dev.pcib"
BRIDGE_WORDS = ("ecam_read", "windows")
DEFAULT_RUNS = 7
DEFAULT_KMOD_RUNS = 5
DEFAULT_DEVPERF_RUNS = 5
# Passes over each device's configuration space, so that one device takes long
# enough to time on its own.
CFG_PASSES = 64
DEFAULT_SPAN = 4 * 1024 * 1024
DEFAULT_MAP_LOOPS = 2000
DEFAULT_UNALIGNED_LOADS = 20000
RESULT_FILES = ("pciebench.json", "pciebench-kept.json", "compat.json", "kmod.json",
                "meta.json", "devices.json", "devperf.json", "kernel_maps.txt")
SERIES_ACTIVE_SUFFIX = ".active"
KERNEL_MAPS_SYSCTL = "vm.pmap.kernel_maps"
KERNEL_MAPS_FILE = "kernel_maps.txt"
KEPT_FILE = "pciebench-kept.json"
COMPAT_FILE = "compat.json"
COMPAT_PROGRAM = "barcompat"
KEEP_OFF = "off"
KEEP_ON = "on"
WRITES_ON = "on"
WRITES_OFF = "off"
PHASE_ALIGNED = "aligned"
PHASE_UNALIGNED = "unaligned"
STATUS_OK = "ok"
STATUS_REFUSED = "refused"


subprocess_execute = runcmd.execute


def write_file(directory, name, text):
    """Whole or not at all, and on the disk before the next step starts."""
    final = os.path.join(directory, name)
    tmp = final + ".tmp"
    with open(tmp, "w") as f:
        f.write(text)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, final)


def write_json(directory, name, doc):
    write_file(directory, name, json.dumps(doc, indent=1) + "\n")


def parse_options(argv):
    opts = {"label": None, "pciebench": "pciebench", "kmod": None,
            "runs": DEFAULT_RUNS, "kmod_runs": DEFAULT_KMOD_RUNS,
            "devperf": None, "devperf_runs": DEFAULT_DEVPERF_RUNS,
            "inventory": None,
            "span": DEFAULT_SPAN, "no_kmod": False, "no_unaligned": False,
            "writes": False, "dir": None, "barcompat": None,
            "no_compat": False}
    flags = {"--no-kmod": "no_kmod", "--no-unaligned": "no_unaligned",
             "--writes": "writes", "--no-compat": "no_compat"}
    values = {"--label": ("label", str), "--pciebench": ("pciebench", str),
              "--barcompat": ("barcompat", str),
              "--kmod": ("kmod", str), "--devperf": ("devperf", str),
              "--devperf-runs": ("devperf_runs", int),
              "--inventory": ("inventory", str), "--runs": ("runs", int),
              "--kmod-runs": ("kmod_runs", int), "--span": ("span", int)}
    it = iter(argv)
    for a in it:
        if a in flags:
            opts[flags[a]] = True
        elif a in values:
            name, conv = values[a]
            try:
                opts[name] = conv(next(it))
            except (StopIteration, ValueError):
                return None
        elif a.startswith("--") or opts["dir"] is not None:
            return None
        else:
            opts["dir"] = a
    if opts["dir"] is None or opts["runs"] < 1 or opts["kmod_runs"] < 1:
        return None
    return opts


def selector_text(sel):
    return "%d:%d:%d:%d" % (sel["domain"], sel["bus"], sel["slot"],
                            sel["function"])


def probes_of(devices_doc):
    """(selector, BAR register) of every readable-looking display BAR."""
    out = []
    for d in devices_doc["devices"]:
        if not d["display"]:
            continue
        for bar in d["bars"]:
            if (bar["prefetchable"] and bar["enabled"] and
                    not bar.get("skipped", False)):
                out.append((selector_text(d["selector"]), bar["reg"]))
    return out


def allow_write_args(probes):
    """--allow-write DEVICE:REG for every BAR that is probed."""
    args = []
    for selector, reg in probes:
        args += ["--allow-write", "%s:%d" % (selector, reg)]
    return args


def has_series(execute):
    """Does this kernel have pcie_device_mappings, and so kept ranges?"""
    return any(execute(["sysctl", "-n", node + SERIES_ACTIVE_SUFFIX])[0] == 0
               for node in SERIES_NODES)


def set_input(execute, key, value):
    rc, _ = execute(["sysctl", "%s.%s=%s" % (SYSCTL_PREFIX, key, value)])
    return rc == 0


def sysctl_dump(execute):
    _, text = execute(["sysctl", SYSCTL_PREFIX])
    values = {}
    for line in text.splitlines():
        if line.startswith(SYSCTL_PREFIX + ".") and ": " in line:
            key, value = line.split(": ", 1)
            values[key[len(SYSCTL_PREFIX) + 1:]] = value.strip()
    return values


def probe_once(execute, selector, reg, span, loads, run, keep=KEEP_OFF,
               writes=False):
    """One measurement by the kernel probe: its inputs, the run, its results."""
    inputs = [("device", selector), ("bar", reg), ("span", span),
              ("unaligned_loads", loads), ("map_loops", DEFAULT_MAP_LOOPS),
              ("keep", keep)]
    # No store is made with the range kept: the mappings are then Normal, and a
    # store through a Normal mapping of a window is the case of the erratum.
    inputs.append(("allow_write", WRITES_ON if writes and keep == KEEP_OFF
                   else WRITES_OFF))
    for key, value in inputs:
        rc, text = execute(["sysctl", "%s.%s=%s" % (SYSCTL_PREFIX, key, value)])
        if rc != 0:
            return {"run": run, "status": "input refused: " + key,
                    "values": {}}
    rc, text = execute(["sysctl", "%s.run=1" % SYSCTL_PREFIX])
    values = sysctl_dump(execute)
    status = STATUS_OK if rc == 0 else "%s: %s" % (
        STATUS_REFUSED, values.get("status", text.strip()))
    return {"run": run, "status": status, "values": values}


def run_kmod(execute, opts, probes, out_dir):
    """The module: the aligned runs of every BAR, then the unaligned loops.

    On a kernel with kept ranges each phase runs without and with the range of
    the BAR kept, and afterwards the tool runs once more inside the kept ranges.
    """
    rc, text = execute(["kldload", opts["kmod"]])
    if rc != 0:
        return 1, "kldload: " + text.strip()
    keeps = [KEEP_OFF, KEEP_ON] if has_series(execute) else [KEEP_OFF]
    doc = {"schema": {"name": KMOD_SCHEMA, "version": RUNNER_VERSION},
           "module": opts["kmod"], "span": opts["span"],
           "probes": [{"device": s, "bar": r, "runs": []} for s, r in probes]}
    phases = [(PHASE_ALIGNED, 0)]
    if not opts["no_unaligned"]:
        phases.append((PHASE_UNALIGNED, DEFAULT_UNALIGNED_LOADS))
    note = (0, "")
    try:
        for phase, loads in phases:
            run_phase(execute, opts, doc, keeps, phase, loads, out_dir)
        if KEEP_ON in keeps:
            note = run_kept(execute, opts, probes, out_dir)
    finally:
        execute(["kldunload", MODULE_NAME])
    return note


def run_phase(execute, opts, doc, keeps, phase, loads, out_dir):
    """One phase of the module: every BAR, with each setting of the kept range."""
    for keep in keeps:
        for probe in doc["probes"]:
            for run in range(opts["kmod_runs"]):
                r = probe_once(execute, probe["device"], probe["bar"],
                               opts["span"], loads, run, keep,
                               opts["writes"])
                r["phase"] = phase
                r["keep"] = keep
                probe["runs"].append(r)
                write_json(out_dir, "kmod.json", doc)


def run_kept(execute, opts, probes, out_dir):
    """The tool once more, with every probed BAR held kept by the module."""
    held, failed = [], []
    try:
        for selector, reg in probes:
            ok = (set_input(execute, "device", selector) and
                  set_input(execute, "bar", reg) and
                  set_input(execute, "hold", KEEP_ON))
            (held if ok else failed).append((selector, reg))
        if failed:
            return 1, "could not hold the range of %s" % ", ".join(
                "%s reg%d" % f for f in failed)
        # Never with --allow-write: the kept ranges give Normal attributes.
        cmd = [opts["pciebench"], "--runs", str(opts["runs"]), "--no-cfg",
               "--no-ram", "--no-exec", "--json"]
        rc, text = execute(cmd)
        if rc != 0:
            return rc, text.strip()
        write_json(out_dir, KEPT_FILE, json.loads(text))
        return 0, ""
    finally:
        for selector, reg in held:
            set_input(execute, "device", selector)
            set_input(execute, "bar", reg)
            set_input(execute, "hold", KEEP_OFF)


def collect_meta(execute, opts):
    def out(cmd):
        return execute(cmd)[1].strip()
    return {"runner_version": RUNNER_VERSION, "label": opts["label"],
            "args": {k: v for k, v in opts.items() if k != "dir"},
            "uname": out(["uname", "-a"]),
            "kernel_ident": out(["sysctl", "-n", "kern.ident"]),
            "kernel_version": out(["sysctl", "-n", "kern.version"]),
            "ncpu": out(["sysctl", "-n", "hw.ncpu"]),
            "loadavg_before": out(["sysctl", "-n", "vm.loadavg"]),
            "uptime": out(["uptime"]),
            "series_sysctls": {node: out(["sysctl", node])
                               for node in SERIES_NODES},
            "series_tunables": {"%s.%s" % (node, knob): out(
                ["kenv", "-q", "%s.%s" % (node, knob)])
                for node in SERIES_NODES for knob in SERIES_KNOBS},
            "bridges": [l for l in out(["sysctl", BRIDGE_SYSCTL]).splitlines()
                        if any(w in l for w in BRIDGE_WORDS)],
            "kldstat": out(["kldstat"]),
            "boot_lines": [l for l in out(["dmesg"]).splitlines()
                           if "PCIe windows" in l or "Device mappings" in l],
            "started": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())}


class Run:
    """One run: the steps in order, each recorded in status.json as it ends."""

    def __init__(self, opts, execute, out):
        self.opts = opts
        self.execute = execute
        self.out = out
        self.dir = opts["dir"]
        self.steps = []
        self.devices = None

    def step(self, name, fn):
        t0 = time.time()
        try:
            rc, note = fn()
        except Exception as e:  # a step must never stop the next one
            rc, note = 1, "%s: %s" % (type(e).__name__, e)
        self.steps.append({"name": name, "rc": rc, "note": note,
                           "seconds": round(time.time() - t0, 1)})
        write_json(self.dir, "status.json", {"steps": self.steps})
        self.out.write("%s: %s\n" % (name, "ok" if rc == 0 else "FAILED " + note))
        self.out.flush()
        return rc

    def do_meta(self):
        write_json(self.dir, "meta.json", collect_meta(self.execute, self.opts))
        rc, text = self.execute(["sysctl", "-n", KERNEL_MAPS_SYSCTL])
        if rc == 0:
            write_file(self.dir, KERNEL_MAPS_FILE, text)
        return 0, ""

    def do_list(self):
        rc, text = self.execute([self.opts["pciebench"], "--list", "--json"])
        if rc != 0:
            return rc, text.strip()
        self.devices = json.loads(text)
        write_json(self.dir, "devices.json", self.devices)
        return 0, ""

    def do_bench(self):
        cmd = [self.opts["pciebench"], "--runs", str(self.opts["runs"]),
               "--cfg-passes", str(CFG_PASSES), "--json"]
        if self.opts["writes"] and self.devices:
            cmd += allow_write_args(probes_of(self.devices))
        rc, text = self.execute(cmd)
        if rc != 0:
            return rc, text.strip()
        write_json(self.dir, "pciebench.json", json.loads(text))
        return 0, ""

    def barcompat_path(self):
        """The compatibility suite: named, or next to pciebench."""
        if self.opts["barcompat"]:
            return self.opts["barcompat"]
        return os.path.join(os.path.dirname(self.opts["pciebench"]),
                            COMPAT_PROGRAM)

    def do_compat(self):
        cmd = [self.barcompat_path(), "--json"]
        if self.opts["writes"] and self.devices:
            cmd += allow_write_args(probes_of(self.devices))
        rc, text = self.execute(cmd)
        if rc != 0:
            return rc, text.strip()
        write_json(self.dir, COMPAT_FILE, json.loads(text))
        return 0, ""

    def do_devperf(self):
        cmd = ["python3", self.opts["devperf"], "--run", "--json", "--runs",
               str(self.opts["devperf_runs"]), "--install-missing"]
        if self.opts["inventory"]:
            cmd += ["--inventory", self.opts["inventory"]]
        rc, text = self.execute(cmd)
        if rc != 0:
            return rc, text.strip() or "devperf exited %d with no output" % rc
        write_json(self.dir, "devperf.json", json.loads(text))
        return 0, ""

    def do_kmod(self):
        probes = probes_of(self.devices) if self.devices else []
        return run_kmod(self.execute, self.opts, probes, self.dir)

    def do_summary(self):
        text = io.StringIO()
        rc = compare.main([self.dir], text)
        write_file(self.dir, "summary.txt", text.getvalue())
        return rc, "" if rc == 0 else "compare.py could not read the results"

    def go(self):
        self.step("meta", self.do_meta)
        self.step("devices", self.do_list)
        self.step("pciebench", self.do_bench)
        if not self.opts["no_compat"]:
            self.step("compat", self.do_compat)
        if self.opts["devperf"]:
            self.step("devperf", self.do_devperf)
        if not self.opts["no_kmod"]:
            self.step("kmod", self.do_kmod)
        self.step("summary", self.do_summary)
        failed = any(s["rc"] != 0 for s in self.steps)
        write_file(self.dir, "done", "failed\n" if failed else "ok\n")
        return 1 if failed else 0


def main(argv, execute=subprocess_execute, out=sys.stdout):
    opts = parse_options(argv)
    if opts is None:
        sys.stderr.write("usage: run_perf.py RESULTS-DIR [options], see the top"
                         " of the file\n")
        return 2
    d = opts["dir"]
    os.makedirs(d, exist_ok=True)
    if any(os.path.exists(os.path.join(d, f)) for f in RESULT_FILES):
        sys.stderr.write("run_perf.py: %s already has results\n" % d)
        return 2
    if opts["label"] is None:
        opts["label"] = os.path.basename(os.path.normpath(d))
    return Run(opts, execute, out).go()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
