#!/usr/bin/env python3
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# The comparison of two kernels device by device (see pciebench-compare(8)).
# The question it answers: does every device that worked under the base kernel
# perform the same under the other one?  Several boots of each kernel go in; a
# device is found again by its location and its identity, both read from the
# result of the boot, and every measure of it is judged against the spread
# within a boot and the spread across the boots, whichever is larger.
import json
import math
import os
import re
import statistics

SCHEMA_NAME = "pciebench.compare.devices"
SCHEMA_VERSION = {"string": "1.0.0", "major": 1, "minor": 0, "patch": 0}

HIGHER = "higher_is_better"
LOWER = "lower_is_better"
NEUTRAL = "neutral"
ROLE_CONTROL = "control"

# What a device or a measure is, as compared.
VERDICT_SAME = "same"
VERDICT_FASTER = "faster"
VERDICT_SLOWER = "slower"
VERDICT_CHANGED = "changed"
# The measure or the device worked under the base kernel and no longer does.
VERDICT_LOST = "lost"
VERDICT_NONE = "not compared"
STATE_BOTH = "both"
STATE_ONLY_BASE = "only under the base"
STATE_ONLY_SERIES = "only under the series"
STATE_IDENTITY = "identity changed"
# The vendor a configuration read returns when nothing answers.
UNREADABLE_VENDORS = ("0000", "ffff")
STATUS_PASS = "pass"
STATUS_FAIL = "fail"
STATUS_NONE = "no_device_in_both"

# The exit status of the comparison.
EXIT_PASS = 0
EXIT_FAIL = 1
EXIT_NO_RESULTS = 2

HOST_KEY = "host"
# The verdicts of a device that make the comparison fail.
FAILING = ("slower", "lost")
SIDE_BASE = "base"
SIDE_SERIES = "series"
DEVICE_PREFIX = "pci"
# The selector in a measure id, "pci12:3:0:0" or "12:3:0:0", between dots.
SELECTOR_IN_ID = re.compile(r"\.(?:pci)?(\d+:\d+:\d+:\d+)\.")
DEVPERF_FILE = "devperf.json"
DEVICES_FILE = "devices.json"
RESULT_FILE = "pciebench.json"
KMOD_FILE = "kmod.json"


def read_json(path):
    with open(path) as f:
        return json.load(f)


def selector_text(sel):
    return "%d:%d:%d:%d" % (sel["domain"], sel["bus"], sel["slot"],
                            sel["function"])


def identity_text(vendor, device):
    return "%04x:%04x" % (vendor, device)


def device_of(mid):
    """The selector a measure id names, or the host."""
    m = SELECTOR_IN_ID.search(mid)
    return m.group(1) if m else HOST_KEY


def entry(median, spread, unit, direction, role):
    return {"median": median, "spread": spread, "unit": unit,
            "direction": direction, "role": role}


# The keys of a kernel-module result that are measures; the others describe
# the run (the BAR, the span, the counts of runs, the versions).
KMOD_MEASURE_KEYS = ("wc_stream_kibps", "uc_stream_kibps",
                     "wc_stream_first_kibps", "wc_stream_second_kibps",
                     "uc_stream_first_kibps", "uc_stream_second_kibps",
                     "wc_memcpy_kibps", "uc_memcpy_kibps", "ram_memcpy_kibps",
                     "wc_unaligned_ps", "wc_unaligned_fixups", "wc_map_ps",
                     "uc_map_ps")


def key_direction(key):
    for suffix, direction in (("_kibps", HIGHER), ("_ps", LOWER)):
        if key.endswith(suffix):
            return direction
    return NEUTRAL


def has_value(m):
    """A measure whose median and spread are finite numbers."""
    return all(isinstance(m.get(k), (int, float)) and math.isfinite(m[k])
               for k in ("median", "spread"))


def pciebench_entries(doc):
    return {m["id"]: entry(m["median"], m["spread"], m["unit"], m["direction"],
                           m["role"]) for m in doc["measures"]
            if m["available"] and has_value(m)}


UNITS = {"_kibps": "KiB/s", "_ps": "ps", "fixups": "count"}


def key_unit(key):
    for suffix, unit in UNITS.items():
        if key.endswith(suffix):
            return unit
    return ""


def number_of(key, text):
    """The number a measure key of the kernel module holds, or None."""
    if key not in KMOD_MEASURE_KEYS:
        return None
    try:
        number = float(text)
    except ValueError:
        return None
    return number if math.isfinite(number) else None


def probe_values(probe):
    """{(key, phase): [numbers]} of the measure keys of the runs of one BAR."""
    values = {}
    for run in probe["runs"]:
        if run["status"] != "ok":
            continue
        for key, text in run["values"].items():
            number = number_of(key, text)
            if number is not None:
                values.setdefault((key, run["phase"]), []).append(number)
    return values


def kmod_entries(doc):
    """Median and spread, over the runs, of each measure key of each BAR."""
    out = {}
    for probe in doc["probes"]:
        for (key, phase), vals in probe_values(probe).items():
            if key.startswith("wc_unaligned") != (phase == "unaligned"):
                continue
            role = ROLE_CONTROL if key.startswith("ram_") else "probe"
            mid = "kmod.%s.reg%d.%s" % (probe["device"], probe["bar"], key)
            out[mid] = entry(statistics.median(vals), max(vals) - min(vals),
                             key_unit(key), key_direction(key), role)
    return out


def devperf_entries(doc):
    out = {}
    for dev in doc["devices"]:
        sel = selector_text(dev["selector"])
        for m in dev["measures"]:
            if m["available"] and has_value(m):
                mid = "devperf.%s%s.%s" % (DEVICE_PREFIX, sel, m["id"])
                out[mid] = entry(m["median"], m["spread"], m["unit"],
                                 m["direction"], m["role"])
    return out


def identities(directory):
    """{selector text: identity text} of the devices a boot saw."""
    path = os.path.join(directory, DEVICES_FILE)
    if not os.path.isfile(path):
        path = os.path.join(directory, RESULT_FILE)
    doc = read_json(path)
    return {selector_text(d["selector"]): identity_text(d["vendor"], d["device"])
            for d in doc["devices"]}


def load_boot(directory):
    """(identities, entries by measure id) of one boot directory."""
    result = os.path.join(directory, RESULT_FILE)
    if not os.path.isfile(result):
        raise FileNotFoundError("no %s in %s" % (RESULT_FILE, directory))
    entries = pciebench_entries(read_json(result))
    for name, reader in ((KMOD_FILE, kmod_entries),
                         (DEVPERF_FILE, devperf_entries)):
        path = os.path.join(directory, name)
        if os.path.isfile(path):
            entries.update(reader(read_json(path)))
    return identities(directory), entries


def side_stats(boots):
    """The value of a measure over the boots of one kernel."""
    medians = [b["median"] for b in boots]
    within = max(b["spread"] for b in boots)
    across = max(medians) - min(medians)
    first = boots[0]
    return {"median": statistics.median(medians), "within": within,
            "across": across, "spread": max(within, across),
            "boots": len(boots), "unit": first["unit"],
            "direction": first["direction"], "role": first["role"]}


def judge(base, series):
    """The delta and verdict of a measure: larger than both spreads, or same."""
    diff = series["median"] - base["median"]
    delta = None
    if base["median"] != 0:
        delta = round(diff / base["median"] * 100.0, 1)
    if abs(diff) <= max(base["spread"], series["spread"]):
        return delta, VERDICT_SAME
    if base["direction"] == NEUTRAL:
        return delta, VERDICT_CHANGED
    better = (diff > 0) == (base["direction"] == HIGHER)
    return delta, VERDICT_FASTER if better else VERDICT_SLOWER


def group_entries(boots):
    """{measure id: [entry of each boot that has it]}."""
    out = {}
    for _, entries in boots:
        for mid, e in entries.items():
            out.setdefault(mid, []).append(e)
    return out


def merged_identities(boots):
    """The identity of each selector over a kernel's boots; None if they differ."""
    out = {}
    for ids, _ in boots:
        for sel, ident in ids.items():
            if out.get(sel, ident) != ident:
                out[sel] = None
            else:
                out[sel] = ident
    return out


def device_state(sel, base_ids, series_ids):
    b, s = base_ids.get(sel), series_ids.get(sel)
    if sel in base_ids and sel not in series_ids:
        return STATE_ONLY_BASE
    if sel in series_ids and sel not in base_ids:
        return STATE_ONLY_SERIES
    return STATE_BOTH if b is not None and b == s else STATE_IDENTITY


def device_verdict(measures):
    kinds = [m["verdict"] for m in measures if m["role"] != ROLE_CONTROL]
    if VERDICT_LOST in kinds:
        return VERDICT_LOST
    if VERDICT_SLOWER in kinds:
        return VERDICT_SLOWER
    if VERDICT_FASTER in kinds:
        return VERDICT_FASTER
    return VERDICT_SAME if kinds else VERDICT_NONE


def lost_row(mid, base, series):
    return {"id": mid, "unit": base["unit"], "direction": base["direction"],
            "role": base["role"], "base": base, "series": series,
            "delta_percent": None, "verdict": VERDICT_LOST}


def compare_one(mid, base_boots, series_boots, nbase, nseries):
    """One measure over the boots; lost if any series boot lacks it."""
    base = side_stats(base_boots)
    if not series_boots:
        return lost_row(mid, base, None)
    series = side_stats(series_boots)
    if len(series_boots) < nseries and len(base_boots) == nbase:
        return lost_row(mid, base, series)
    delta, verdict = judge(base, series)
    return {"id": mid, "unit": base["unit"], "direction": base["direction"],
            "role": base["role"], "base": base, "series": series,
            "delta_percent": delta, "verdict": verdict}


def compare_measures(base_by_id, series_by_id, nbase, nseries):
    """{selector or host: [rows]} of every measure the base kernel has."""
    out = {}
    for mid in sorted(base_by_id):
        out.setdefault(device_of(mid), []).append(compare_one(
            mid, base_by_id[mid], series_by_id.get(mid, []), nbase, nseries))
    return out


def unreadable(identity):
    return identity is not None and identity.split(":")[0] in UNREADABLE_VENDORS


def device_lost(state, series_identity):
    """A device the base kernel had and the series does not give back."""
    return state == STATE_ONLY_BASE or (
        state == STATE_IDENTITY and unreadable(series_identity))


def build_device(sel, state, base_ids, series_ids, measures):
    lost = device_lost(state, series_ids.get(sel))
    verdict = VERDICT_NONE
    if lost:
        verdict = VERDICT_LOST
    elif state == STATE_BOTH and measures:
        verdict = device_verdict(measures)
    return {"selector": DEVICE_PREFIX + sel, "state": state,
            "identity_base": base_ids.get(sel),
            "identity_series": series_ids.get(sel),
            "verdict": verdict, "measures": measures}


def build(base_dirs, series_dirs):
    base = [load_boot(d) for d in base_dirs]
    series = [load_boot(d) for d in series_dirs]
    base_ids, series_ids = merged_identities(base), merged_identities(series)
    rows = compare_measures(group_entries(base), group_entries(series),
                            len(base), len(series))
    devices = []
    for sel in sorted(set(base_ids) | set(series_ids), key=_sel_order):
        state = device_state(sel, base_ids, series_ids)
        measures = rows.get(sel, []) if state == STATE_BOTH else []
        devices.append(build_device(sel, state, base_ids, series_ids,
                                    measures))
    compared = [d for d in devices if d["measures"]]
    failed = [d for d in devices if d["verdict"] in FAILING]
    if failed:
        status = STATUS_FAIL
    else:
        status = STATUS_PASS if compared else STATUS_NONE
    return {"schema": {"name": SCHEMA_NAME, "version": SCHEMA_VERSION},
            "status": status, "boots": {SIDE_BASE: len(base),
                                        SIDE_SERIES: len(series)},
            "devices": devices, "controls": rows.get(HOST_KEY, [])}


def _sel_order(sel):
    return tuple(int(x) for x in sel.split(":"))


def failing_items(doc):
    """(device, measure or None) for every slower or lost measure or device."""
    out = []
    for d in doc["devices"]:
        if d["verdict"] == VERDICT_LOST and d["state"] != STATE_BOTH:
            out.append((d, None))
        out.extend((d, m) for m in d["measures"]
                   if m["verdict"] in FAILING and m["role"] != ROLE_CONTROL)
    return out


def moved_controls(doc):
    """Every control row, host-level or beside a device, that moved."""
    rows = list(doc["controls"]) + [m for d in doc["devices"]
                                    for m in d["measures"]]
    return [c for c in rows
            if c["role"] == ROLE_CONTROL and c["verdict"] != VERDICT_SAME]


def failing_text(d, m):
    who = "%s (%s)" % (d["selector"], d["identity_base"])
    if m is None:
        return "%s lost: %s" % (who, d["state"])
    if m["verdict"] == VERDICT_LOST:
        return "%s %s lost" % (who, m["id"])
    return "%s %s slower %+.1f%%" % (who, m["id"], m["delta_percent"] or 0.0)


def headline(doc):
    if doc["status"] == STATUS_NONE:
        return "NO RESULT: no device is present under both kernels"
    if doc["status"] == STATUS_PASS:
        return "PASS: no device that worked before is slower"
    return "FAIL: " + "; ".join(failing_text(d, m)
                                 for d, m in failing_items(doc))


def stats_text(s):
    if s is None:
        return "-"
    return "%.6g (+-%.3g)" % (s["median"], s["spread"] / 2)


def delta_text(delta):
    return "n/a" if delta is None else "%+.1f%%" % delta


def text_devices(doc, out):
    out.write("%-14s %-10s %-24s %s\n" % ("device", "identity", "state",
                                          "verdict"))
    for d in doc["devices"]:
        ident = d["identity_base"] or d["identity_series"] or "-"
        if d["state"] == STATE_IDENTITY:
            ident = "%s>%s" % (d["identity_base"], d["identity_series"])
        out.write("%-14s %-10s %-24s %s\n" % (d["selector"], ident, d["state"],
                                              d["verdict"]))


def text_measure(who, m, out):
    flag = "" if m["verdict"] == VERDICT_SAME else " *"
    out.write("%-14s %-52s %s | %s %s %s%s\n" % (
        who, m["id"], stats_text(m["base"]), stats_text(m["series"]),
        delta_text(m["delta_percent"]), m["verdict"], flag))


def text_report(doc, out):
    out.write(headline(doc) + "\n")
    moved = moved_controls(doc)
    if moved:
        out.write("WARNING: a control moved, the boots may not be comparable: "
                  + ", ".join(c["id"] for c in moved) + "\n")
    out.write("Boots: %d base, %d series.  A measure is slower or faster only "
              "when the medians differ by more than the larger spread, within "
              "a boot or across the boots; * marks such a measure, and +- is "
              "half the range of the runs.\n\n"
              % (doc["boots"][SIDE_BASE], doc["boots"][SIDE_SERIES]))
    text_devices(doc, out)
    out.write("\nPer measure (base | series | difference):\n")
    for d in doc["devices"]:
        for m in d["measures"]:
            text_measure(d["selector"], m, out)
    for c in doc["controls"]:
        text_measure(HOST_KEY, c, out)


def main_devices(base_dirs, series_dirs, as_json, out, err):
    """Compare two groups of boot directories; the exit status."""
    try:
        doc = build(base_dirs, series_dirs)
    except (OSError, KeyError, ValueError) as e:
        err.write("compare.py: %s\n" % e)
        return EXIT_NO_RESULTS
    if as_json:
        json.dump(doc, out)
        out.write("\n")
    else:
        text_report(doc, out)
    if doc["status"] == STATUS_NONE:
        err.write("compare.py: no device is present under both kernels\n")
        return EXIT_NO_RESULTS
    return EXIT_FAIL if doc["status"] == STATUS_FAIL else EXIT_PASS
