"""Fake result directories for the tests of the compare script and the runner."""
import json
import os


def version(s):
    major, minor, patch = (int(x) for x in s.split("."))
    return {"string": s, "major": major, "minor": minor, "patch": patch}


def measure(mid, median, spread, unit="MiB/s", direction="higher_is_better",
            role="probe"):
    return {"id": mid, "title": mid, "role": role, "available": True,
            "unit": unit, "direction": direction, "median": median,
            "min": median - spread / 2, "max": median + spread / 2,
            "spread": spread, "values": [median - spread / 2, median,
                                         median + spread / 2]}


def unavailable(mid, code="skipped"):
    return {"id": mid, "title": mid, "role": "probe", "available": False,
            "reason_code": code, "reason": "because"}


def write_result(directory, label, measures, sysctls=None, kmod=None,
                 ident="GENERIC"):
    os.makedirs(directory, exist_ok=True)
    result = {"schema": {"name": "pciebench.result",
                         "version": version("1.0.0")},
              "tool": {"name": "pciebench", "version": version("1.0.0")},
              "host": {"hostname": "h", "machine": "arm64",
                       "os_release": "16", "kernel_ident": ident,
                       "kernel_version": "FreeBSD", "ncpu": 128},
              "started": "2026-12-09T09:00:00Z", "runs": 3,
              "options": {"bar_span_bytes": 1, "random_loads": 1,
                          "cfg_passes": 1, "ram_bytes": 1, "ram_copies": 1,
                          "exec_count": 1},
              "devices": [], "measures": measures, "mappings": [],
              "sysctls": sysctls or []}
    with open(os.path.join(directory, "pciebench.json"), "w") as f:
        json.dump(result, f)
    with open(os.path.join(directory, "meta.json"), "w") as f:
        json.dump({"label": label, "kernel_ident": ident}, f)
    if kmod is not None:
        with open(os.path.join(directory, "kmod.json"), "w") as f:
            json.dump(kmod, f)


def kmod_doc(runs):
    """runs: {(device, bar, phase): [ {key: value}, ... ]}"""
    probes = {}
    for (dev, bar, phase), lst in runs.items():
        p = probes.setdefault((dev, bar), {"device": dev, "bar": bar,
                                           "runs": []})
        for i, values in enumerate(lst):
            p["runs"].append({"run": i, "phase": phase, "status": "ok",
                              "values": values})
    return {"schema": {"name": "pciebench.kmod-result",
                       "version": version("1.0.0")},
            "probes": list(probes.values())}


def write_devices(directory, devices):
    """devices: [(domain, bus, slot, function, vendor, device)], as devices.json."""
    os.makedirs(directory, exist_ok=True)
    doc = {"schema": {"name": "pciebench.list", "version": version("1.1.0")},
           "devices": [{"selector": {"domain": d, "bus": b, "slot": s,
                                     "function": f},
                        "vendor": v, "device": dev, "class": 0, "subclass": 0,
                        "display": False, "bars": []}
                       for d, b, s, f, v, dev in devices]}
    with open(os.path.join(directory, "devices.json"), "w") as out:
        json.dump(doc, out)


def write_boot(directory, label, devices, measures, devperf=None, kmod=None,
               kept=None, maps=None):
    """One boot: the result, its device list and, if given, the devperf
    document, the kernel module result, the measures of the run inside the kept
    ranges (as the result of that run) and the text of the kernel maps."""
    write_result(directory, label, measures, kmod=kmod)
    write_devices(directory, devices)
    if devperf is not None:
        with open(os.path.join(directory, "devperf.json"), "w") as out:
            json.dump(devperf, out)
    if kept is not None:
        write_result(os.path.join(directory, "kept-tmp"), label, kept)
        os.replace(os.path.join(directory, "kept-tmp", "pciebench.json"),
                   os.path.join(directory, "pciebench-kept.json"))
        os.remove(os.path.join(directory, "kept-tmp", "meta.json"))
        os.rmdir(os.path.join(directory, "kept-tmp"))
    if maps is not None:
        with open(os.path.join(directory, "kernel_maps.txt"), "w") as out:
            out.write(maps)


def kernel_maps_x86(*ranges):
    """The same as the amd64 kernel prints it: four permission letters, three counts."""
    lines = ["", "Kernel map:"]
    for start, end, mode in ranges:
        lines.append("0x%016x-0x%016x rwxs %s 0 0 3" % (start, end, mode))
    return "\n".join(lines) + "\n"


def kernel_maps(*ranges):
    """The text of sysctl vm.pmap.kernel_maps for (start, end, mode) ranges."""
    lines = ["", "Kernel map:"]
    for start, end, mode in ranges:
        lines.append("0x%016x-0x%016x rw-sX--- %6s 0 0 0 0 1" % (start, end,
                                                                 mode))
    return "\n".join(lines) + "\n"
