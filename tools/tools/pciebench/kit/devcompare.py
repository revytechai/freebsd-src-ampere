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
import bisect
import json
import math
import os
import re
import statistics

SCHEMA_NAME = "pciebench.compare.devices"
SCHEMA_VERSION = {"string": "1.3.0", "major": 1, "minor": 3, "patch": 0}

# What the fix changes by its nature, and what it must leave alone.  A measure
# of the first class is reported as a cost and never fails the comparison; a
# measure of the second fails it when it is slower.
MEASURE_CLASS_UNCHANGED_BY_FIX = "unchanged_by_fix"
MEASURE_CLASS_CHANGED_BY_FIX = "changed_by_fix"
# The first pass of a mapping that cannot write is not in the class: a kernel
# gives such a mapping the read attribute of the architecture, so its first pass
# is what it was without the fix, and a miss is a failure.  What stays in the
# class is what needs a mapping that can write (the rw row and the stores), the
# sixteen-byte load passes, the copies and the unaligned loop.
CHANGED_BY_FIX = re.compile(
    r"\.rw\.|_ldp16_kibps$|(^|\.)copy_(toio|fromio|memset|fixups)_|"
    r"\.write_bw_\d+$|_write\d+_kibps$|\.wc_unaligned_(ps|fixups)$|"
    r"(^|\.)console\.")
# How the comparison is made: the kernels as they are, or the series' kernel
# with the BARs kept, which gives the attributes that were asked for.
MODE_FIX = "fix"
MODE_KEPT = "kept"
KEEP_OFF = "off"
KEEP_ON = "on"
KEPT_PREFIX = "kmodkept"
KMOD_PREFIX = "kmod"
KEPT_FILE = "pciebench-kept.json"
# The keys of the module that say whether a first pass was cold: wc_stream_first
# _kibps goes with wc_windows_fresh.
FIRST_PASS_SUFFIX = "_stream_first_kibps"
FRESH_SUFFIX = "_windows_fresh"
# A kernel without the alignment fixup panics on a misaligned access to a
# window, so the module makes none there: the rows of the shapes that are not
# aligned and the unaligned loop are "not run: no kernel alignment fixup", and
# are not compared (the module's misaligned_ok is 0 for the run).
MISALIGNED_OK_KEY = "misaligned_ok"
NO_FIXUP_NOT_RUN = re.compile(
    r"^(wc_unaligned_(ps|fixups)|copy_[a-z]+_mismatched(_kibps)?|"
    r"copy_fixups_mismatched)$")
# The first pass of the sixteen-byte loads has a window of its own.
LDP16_FIRST_KEY = "wc_stream_first_ldp16_kibps"
LDP16_FRESH_KEY = "ldp16_windows_fresh"
# Whether the kernel has a copy of its own for a window: said by the module.
COPY_FRAMEWORK_KEY = "copy_framework"
COPY_FRAMEWORK_YES = "yes"
COPY_FIXUPS = re.compile(r"(^|\.)copy_fixups_(matched|mismatched)$")
COPY_RATE = re.compile(r"^(.*copy_(?:toio|fromio|memset)_)mismatched_kibps$")
MAPS_FILE = "kernel_maps.txt"
# The kernel maps: a mapping asked as write-combining or uncacheable may become
# Device; nothing else may change.
# On arm64 write-through (write-combining) and uncacheable become Device; on
# amd64 write-combining becomes uncacheable (PAT).  Nothing else may change, and
# each architecture has its own list: the shape of the lines says which it is.
ARCH_ARM64 = "arm64"
ARCH_X86 = "x86"
MAP_CHANGES_ALLOWED = {
    ARCH_ARM64: (("WT", "DEV-BULK"), ("WT", "DEV"), ("UC", "DEV"),
                 ("UC", "DEV-BULK")),
    ARCH_X86: (("WC", "UC"),),
}
MAPS_COMPARED = "compared"
MAPS_NOT_COMPARED = "not compared"
# arm64 prints five counts after the mode, amd64 three.
MAP_LINE = re.compile(r"^0x([0-9a-f]+)-0x([0-9a-f]+)\s+\S+\s+(\S+)\s+"
                      r"\d+ \d+ \d+( \d+ \d+)?\s*$")
# The totals of the configuration reads of every device of a boot.
TOTAL_ID = re.compile(r"^cfg\.read\.w\d+$")
VERDICT_NOT_JUDGED = "not judged"
NOTE_DEVICE_SETS = "device sets differ: not judged"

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


def measure_class(mid):
    """Does the fix change this measure by its nature, or must it not?"""
    if CHANGED_BY_FIX.search(mid):
        return MEASURE_CLASS_CHANGED_BY_FIX
    return MEASURE_CLASS_UNCHANGED_BY_FIX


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
                     "dev_write8_kibps", "dev_write16_kibps",
                     "write_mismatches",
                     "wc_unaligned_ps", "wc_unaligned_fixups", "wc_map_ps",
                     "uc_map_ps", LDP16_FIRST_KEY,
                     "wc_stream_second_ldp16_kibps",
                     "copy_toio_matched_kibps", "copy_toio_mismatched_kibps",
                     "copy_fromio_matched_kibps",
                     "copy_fromio_mismatched_kibps",
                     "copy_memset_matched_kibps",
                     "copy_memset_mismatched_kibps",
                     "copy_fixups_matched", "copy_fixups_mismatched")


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


UNITS = {"_kibps": "KiB/s", "_ps": "ps", "fixups": "count",
         "write_mismatches": "count", "_matched": "count",
         "_mismatched": "count"}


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


def fresh_key(key):
    """The key that says whether the first pass of this key was cold, or None."""
    if key == LDP16_FIRST_KEY:
        return LDP16_FRESH_KEY
    if key.endswith(FIRST_PASS_SUFFIX):
        return key[:-len(FIRST_PASS_SUFFIX)] + FRESH_SUFFIX
    return None


def probe_values(probe):
    """{(key, phase, keep): [numbers]} of the measure keys of one BAR's runs.

    A run that has no word for the kept range was made with it off, as every
    run of an older result was.  The first pass of a mapping whose window may
    have been read before (its windows_fresh is 0) is not a cold first pass and
    is left out; the other mapping of the run keeps its own.
    """
    values = {}
    for run in probe["runs"]:
        if run["status"] != "ok":
            continue
        keep = run.get("keep", KEEP_OFF)
        no_fixup = run["values"].get(MISALIGNED_OK_KEY) == "0"
        for key, text in run["values"].items():
            if no_fixup and NO_FIXUP_NOT_RUN.match(key):
                continue
            if run["values"].get(fresh_key(key), "1") == "0":
                continue
            number = number_of(key, text)
            if number is not None:
                values.setdefault((key, run["phase"], keep), []).append(number)
    return values


def kmod_entries(doc, keep=KEEP_OFF):
    """Median and spread, over the runs, of each measure key of each BAR made
    with the range of the BAR kept as the word says."""
    out = {}
    prefix = KMOD_PREFIX if keep == KEEP_OFF else KEPT_PREFIX
    for probe in doc["probes"]:
        for (key, phase, kept), vals in probe_values(probe).items():
            if kept != keep:
                continue
            if key.startswith("wc_unaligned") != (phase == "unaligned"):
                continue
            role = ROLE_CONTROL if key.startswith("ram_") else "probe"
            mid = "%s.%s.reg%d.%s" % (prefix, probe["device"], probe["bar"],
                                      key)
            out[mid] = entry(statistics.median(vals), max(vals) - min(vals),
                             key_unit(key), key_direction(key), role)
    return out


def namespace_labels(dev):
    """{disk name: "ns<id>"} of a device of a devperf result.  An older result
    has the names only, and then the namespaces are numbered from 1 in the
    order listed (one for each controller, which is every disk seen so far)."""
    facts = dev.get("facts", {})
    ids = facts.get("namespace_ids", {})
    return {name: "ns%d" % ids.get(name, i + 1)
            for i, name in enumerate(facts.get("namespaces", []))}


def devperf_entries(doc):
    out = {}
    for m in doc.get("console", {}).get("measures", []):
        if m["available"] and has_value(m):
            out["devperf." + m["id"]] = entry(m["median"], m["spread"],
                                              m["unit"], m["direction"],
                                              m["role"])
    for dev in doc["devices"]:
        sel = selector_text(dev["selector"])
        labels = namespace_labels(dev)
        for m in dev["measures"]:
            if m["available"] and has_value(m):
                mid = "devperf.%s%s.%s" % (DEVICE_PREFIX, sel, m["id"])
                for name, label in labels.items():
                    mid = mid.replace(".nvme.%s." % name,
                                      ".nvme.%s." % label)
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


def load_boot(directory, kept=False):
    """(identities, entries by measure id) of one boot directory.

    With kept, the figures the module took with the range of the BAR kept, and
    those of the tool's run inside the kept ranges, take the place of the
    ones of the ordinary runs.
    """
    result = os.path.join(directory, RESULT_FILE)
    if not os.path.isfile(result):
        raise FileNotFoundError("no %s in %s" % (RESULT_FILE, directory))
    entries = pciebench_entries(read_json(result))
    for name, reader in ((KMOD_FILE, kmod_entries),
                         (DEVPERF_FILE, devperf_entries)):
        path = os.path.join(directory, name)
        if os.path.isfile(path):
            entries.update(reader(read_json(path)))
    if kept:
        entries.update(kept_entries(directory))
    return identities(directory), entries


def kept_entries(directory):
    """The entries of a boot taken with the BARs kept, under the usual ids."""
    out = {}
    path = os.path.join(directory, KMOD_FILE)
    if os.path.isfile(path):
        for mid, e in kmod_entries(read_json(path), KEEP_ON).items():
            out[KMOD_PREFIX + mid[len(KEPT_PREFIX):]] = e
    path = os.path.join(directory, KEPT_FILE)
    if os.path.isfile(path):
        out.update(pciebench_entries(read_json(path)))
    return out


def has_kept_run(directory):
    return os.path.isfile(os.path.join(directory, KEPT_FILE))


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


def judged(m, mode):
    """Does this measure count towards the verdict of the comparison?"""
    if m["role"] == ROLE_CONTROL:
        return False
    # A measure that was there and is gone is a failure whatever its class.
    return (mode == MODE_KEPT or m["verdict"] == VERDICT_LOST or
            m["class"] == MEASURE_CLASS_UNCHANGED_BY_FIX)


def device_verdict(measures, mode=MODE_FIX):
    kinds = [m["verdict"] for m in measures if judged(m, mode)]
    if VERDICT_LOST in kinds:
        return VERDICT_LOST
    if VERDICT_SLOWER in kinds:
        return VERDICT_SLOWER
    if VERDICT_FASTER in kinds:
        return VERDICT_FASTER
    return VERDICT_SAME if kinds else VERDICT_NONE


def lost_row(mid, base, series):
    return {"id": mid, "class": measure_class(mid), "unit": base["unit"],
            "direction": base["direction"], "role": base["role"],
            "base": base, "series": series, "delta_percent": None,
            "verdict": VERDICT_LOST}


def compare_one(mid, base_boots, series_boots, nbase, nseries):
    """One measure over the boots; lost if any series boot lacks it."""
    base = side_stats(base_boots)
    if not series_boots:
        return lost_row(mid, base, None)
    series = side_stats(series_boots)
    if len(series_boots) < nseries and len(base_boots) == nbase:
        return lost_row(mid, base, series)
    delta, verdict = judge(base, series)
    return {"id": mid, "class": measure_class(mid), "unit": base["unit"],
            "direction": base["direction"], "role": base["role"],
            "base": base, "series": series, "delta_percent": delta,
            "verdict": verdict}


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


def build_device(sel, state, base_ids, series_ids, measures, mode=MODE_FIX):
    lost = device_lost(state, series_ids.get(sel))
    verdict = VERDICT_NONE
    if lost:
        verdict = VERDICT_LOST
    elif state == STATE_BOTH and measures:
        verdict = device_verdict(measures, mode)
    return {"selector": DEVICE_PREFIX + sel, "state": state,
            "identity_base": base_ids.get(sel),
            "identity_series": series_ids.get(sel),
            "verdict": verdict, "measures": measures}


def cost_factor(row):
    """How many times slower the series is: 1 is the same, 2 is twice as slow."""
    base, series = row["base"], row["series"]
    if series is None or base["median"] == 0 or series["median"] == 0:
        return None
    if row["direction"] == HIGHER:
        return base["median"] / series["median"]
    return series["median"] / base["median"]


def cost_row(row):
    base, series = row["base"], row["series"]
    return {"id": row["id"], "class": row["class"], "unit": row["unit"],
            "direction": row["direction"], "base": base, "series": series,
            "spread_base": base["spread"], "spread_series": series["spread"],
            "factor": cost_factor(row), "delta_percent": row["delta_percent"],
            "verdict": row["verdict"]}


def copy_factor(sibling, mismatched):
    """(whether both rates are there, how many times slower the mismatched one
    is).  A rate of zero gives a factor of None rather than a division by it."""
    if sibling is None or mismatched is None:
        return (False, None)
    if mismatched["median"] == 0:
        return (True, None)
    return (True, sibling["median"] / mismatched["median"])


def matched_factors(rows):
    """{id of a mismatched copy rate: {base, series}}: how many times slower a
    copy whose ends do not match is than the one whose ends do, in each kernel.
    A side that is absent (a base boot whose module predates the copies) is
    skipped, and the pair is left out unless both kernels have it."""
    by_id = {m["id"]: m for m in rows}
    out = {}
    for mid, m in by_id.items():
        hit = COPY_RATE.match(mid)
        sibling = by_id.get(hit.group(1) + "matched_kibps") if hit else None
        if sibling is None or m["series"] is None or \
                sibling["series"] is None:
            continue
        base_ok, base = copy_factor(sibling["base"], m["base"])
        series_ok, series = copy_factor(sibling["series"], m["series"])
        if base_ok and series_ok:
            out[mid] = {"base": base, "series": series}
    return out


def costs_of(devices, controls):
    """The measures that the fix changes by its nature, in both kernels."""
    rows = [m for d in devices for m in d["measures"]] + list(controls)
    pairs = matched_factors(rows)
    out = []
    for m in rows:
        if m["class"] != MEASURE_CLASS_CHANGED_BY_FIX or \
                m["series"] is None or m["verdict"] == VERDICT_LOST:
            continue
        row = cost_row(m)
        if m["id"] in pairs:
            row["matched_over_mismatched"] = pairs[m["id"]]
        out.append(row)
    return out


def not_judge_totals(controls, devices):
    """The totals of the configuration reads cover the devices of the boot, and
    are not comparable when the two kernels list different devices."""
    if all(d["state"] == STATE_BOTH for d in devices):
        return
    for row in controls:
        if TOTAL_ID.match(row["id"]):
            row["verdict"] = VERDICT_NOT_JUDGED
            row["note"] = NOTE_DEVICE_SETS


def read_maps(directory):
    path = os.path.join(directory, MAPS_FILE)
    if not os.path.isfile(path):
        return None
    with open(path) as f:
        return f.read()


def parse_maps(text):
    """[(start, end, mode)] of a kernel_maps.txt, in address order."""
    out = []
    for line in text.splitlines():
        m = MAP_LINE.match(line.strip())
        if m:
            out.append((int(m.group(1), 16), int(m.group(2), 16), m.group(3)))
    return sorted(out)


def maps_arch(text):
    """arm64 prints five counts after the mode, x86 three; arm64 if unsure."""
    for line in text.splitlines():
        m = MAP_LINE.match(line.strip())
        if m:
            return ARCH_ARM64 if m.group(4) else ARCH_X86
    return ARCH_ARM64


def mode_at(ranges, starts, x):
    i = bisect.bisect_right(starts, x) - 1
    if i >= 0 and ranges[i][0] <= x < ranges[i][1]:
        return ranges[i][2]
    return None


# The mode of a range whose attribute differs between the boots of one kernel.
UNSTABLE_MODE = "(differs between boots)"


def stable_ranges(range_lists):
    """One map from the maps of several boots of one kernel: a range keeps its
    attribute when every boot has it so, and is unstable when the boots differ.

    The kernel gives a dynamic range of its address space (a mapping made at
    run time, a buffer) another attribute from boot to boot as it reuses the
    address, so those cannot be told from a change of the series.  What every
    boot of a kernel maps the same way is what the kernel does.
    """
    if len(range_lists) == 1:
        return range_lists[0]
    points = sorted({p for rl in range_lists for r in rl for p in r[:2]})
    starts = [[r[0] for r in rl] for rl in range_lists]
    out = []
    for lo, hi in zip(points, points[1:]):
        modes = [mode_at(rl, st, lo) for rl, st in zip(range_lists, starts)]
        if all(m is None for m in modes):
            continue
        mode = modes[0] if len(set(modes)) == 1 else UNSTABLE_MODE
        if out and out[-1][1] == lo and out[-1][2] == mode:
            out[-1] = (out[-1][0], hi, mode)
        else:
            out.append((lo, hi, mode))
    return out


def map_changes(base_ranges, series_ranges, arch=ARCH_ARM64):
    """(changes, bytes only in the base, bytes only in the series, unstable
    bytes) between two kernel maps; a change is a range that both have, that
    is stable in both, and whose mode differs."""
    points = sorted({p for r in base_ranges + series_ranges for p in r[:2]})
    base_starts = [r[0] for r in base_ranges]
    series_starts = [r[0] for r in series_ranges]
    changes, only_base, only_series, unstable = [], 0, 0, 0
    for lo, hi in zip(points, points[1:]):
        old = mode_at(base_ranges, base_starts, lo)
        new = mode_at(series_ranges, series_starts, lo)
        if old is None and new is None:
            continue
        if UNSTABLE_MODE in (old, new):
            unstable += hi - lo
        elif old is None:
            only_series += hi - lo
        elif new is None:
            only_base += hi - lo
        elif old != new:
            if changes and changes[-1]["end"] == lo and \
                    (changes[-1]["from"], changes[-1]["to"]) == (old, new):
                changes[-1]["end"] = hi
            else:
                changes.append({"start": lo, "end": hi, "from": old,
                                "to": new})
    for c in changes:
        c["allowed"] = (c["from"], c["to"]) in MAP_CHANGES_ALLOWED[arch]
    return changes, only_base, only_series, unstable


def maps_report(base_dirs, series_dirs):
    """The attribute changes between the kernel maps of the boots of each
    kernel; a base that has none, or a series that has none, is not compared."""
    texts = {}
    for side, dirs in ((SIDE_BASE, base_dirs), (SIDE_SERIES, series_dirs)):
        texts[side] = [t for t in (read_maps(d) for d in dirs)
                       if t is not None]
    if not texts[SIDE_BASE] or not texts[SIDE_SERIES]:
        missing = [s for s in (SIDE_BASE, SIDE_SERIES) if not texts[s]]
        return {"state": MAPS_NOT_COMPARED, "changes": [],
                "reason": "no %s in a %s boot" % (MAPS_FILE,
                                                  " or a ".join(missing)),
                "only_base_bytes": 0, "only_series_bytes": 0,
                "unstable_bytes": 0}
    parsed = {s: [parse_maps(t) for t in texts[s]] for s in texts}
    for side in (SIDE_BASE, SIDE_SERIES):
        if not all(parsed[side]):
            return {"state": MAPS_NOT_COMPARED, "changes": [],
                    "reason": "no range could be read from the %s maps" % side,
                    "only_base_bytes": 0, "only_series_bytes": 0,
                    "unstable_bytes": 0}
    changes, only_base, only_series, unstable = map_changes(
        stable_ranges(parsed[SIDE_BASE]), stable_ranges(parsed[SIDE_SERIES]),
        maps_arch(texts[SIDE_SERIES][0]))
    return {"state": MAPS_COMPARED, "changes": changes,
            "only_base_bytes": only_base, "only_series_bytes": only_series,
            "unstable_bytes": unstable}


def granted_of(directory, side):
    """[{side, device, bar, keep, wc, uc}] the module's mappings got in a boot."""
    path = os.path.join(directory, KMOD_FILE)
    if not os.path.isfile(path):
        return []
    seen, out = set(), []
    for probe in read_json(path)["probes"]:
        for run in probe["runs"]:
            keep = run.get("keep", KEEP_OFF)
            key = (probe["device"], probe["bar"], keep)
            values = run["values"]
            if run["status"] != "ok" or key in seen or \
                    "wc_granted" not in values:
                continue
            seen.add(key)
            out.append({"side": side, "device": probe["device"],
                        "bar": probe["bar"], "keep": keep,
                        "wc": values["wc_granted"],
                        "uc": values.get("uc_granted", "unknown")})
    return out


def granted_report(base_dirs, series_dirs):
    """What the module's mappings got, from the first boot of each kernel."""
    out = []
    for side, dirs in ((SIDE_BASE, base_dirs), (SIDE_SERIES, series_dirs)):
        out += granted_of(dirs[0], side) if dirs else []
    return out


def copy_framework_of(directory):
    """True when the module of this boot said the kernel has a copy of its own
    for a window (it was built against one), False when it said not, None when
    it said nothing."""
    path = os.path.join(directory, KMOD_FILE)
    if not os.path.isfile(path):
        return None
    for probe in read_json(path)["probes"]:
        for run in probe["runs"]:
            word = run["values"].get(COPY_FRAMEWORK_KEY)
            if run["status"] == "ok" and word is not None:
                return word == COPY_FRAMEWORK_YES
    return None


def copy_fixups_found(series_dirs, series_by_id):
    """The measures of copy fixups of a series kernel that has its own copy of
    a window and still counts one: that copy is to make no unaligned access."""
    if not any(copy_framework_of(d) for d in series_dirs):
        return []
    return [{"id": mid, "median": max(e["median"] for e in entries)}
            for mid, entries in sorted(series_by_id.items())
            if COPY_FIXUPS.search(mid) and
            max(e["median"] for e in entries) != 0]


def build(base_dirs, series_dirs, kept=False):
    mode = MODE_KEPT if kept else MODE_FIX
    base = [load_boot(d, kept) for d in base_dirs]
    series = [load_boot(d, kept) for d in series_dirs]
    base_ids, series_ids = merged_identities(base), merged_identities(series)
    rows = compare_measures(group_entries(base), group_entries(series),
                            len(base), len(series))
    devices = []
    for sel in sorted(set(base_ids) | set(series_ids), key=_sel_order):
        state = device_state(sel, base_ids, series_ids)
        measures = rows.get(sel, []) if state == STATE_BOTH else []
        devices.append(build_device(sel, state, base_ids, series_ids,
                                    measures, mode))
    controls = rows.get(HOST_KEY, [])
    not_judge_totals(controls, devices)
    maps = maps_report(base_dirs, series_dirs)
    no_kept = [d for d in series_dirs if kept and not has_kept_run(d)]
    compared = [d for d in devices if d["measures"]]
    failed = [d for d in devices if d["verdict"] in FAILING]
    forbidden = [c for c in maps["changes"] if not c["allowed"]]
    copy_fixups = copy_fixups_found(series_dirs, group_entries(series))
    if failed or forbidden or no_kept or copy_fixups:
        status = STATUS_FAIL
    else:
        status = STATUS_PASS if compared else STATUS_NONE
    return {"schema": {"name": SCHEMA_NAME, "version": SCHEMA_VERSION},
            "status": status, "mode": mode,
            "boots": {SIDE_BASE: len(base), SIDE_SERIES: len(series)},
            "devices": devices, "controls": controls,
            "costs": costs_of(devices, controls), "kernel_maps": maps,
            "granted": granted_report(base_dirs, series_dirs),
            "kept_missing": no_kept, "copy_fixups": copy_fixups}


def _sel_order(sel):
    return tuple(int(x) for x in sel.split(":"))


def failing_items(doc):
    """(device, measure or None) for every slower or lost measure or device."""
    out = []
    for d in doc["devices"]:
        if d["verdict"] == VERDICT_LOST and d["state"] != STATE_BOTH:
            out.append((d, None))
        out.extend((d, m) for m in d["measures"]
                   if m["verdict"] in FAILING and judged(m, doc["mode"]))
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


def map_text(c):
    return "kernel map 0x%016x-0x%016x %s -> %s" % (c["start"], c["end"],
                                                    c["from"], c["to"])


def headline(doc):
    if doc["status"] == STATUS_NONE:
        return "NO RESULT: no device is present under both kernels"
    if doc["status"] == STATUS_PASS:
        return "PASS: no device that worked before is slower"
    items = [failing_text(d, m) for d, m in failing_items(doc)]
    items += [map_text(c) + " (not a mapping asked as write-combining or "
              "uncacheable)" for c in doc["kernel_maps"]["changes"]
              if not c["allowed"]]
    items += ["%s is %g: the kernel's copy of a window must make no "
              "unaligned access" % (c["id"], c["median"])
              for c in doc.get("copy_fixups", [])]
    if doc["kept_missing"]:
        items.append("no run inside the kept ranges (%s) in: %s" % (
            KEPT_FILE, ", ".join(doc["kept_missing"])))
    return "FAIL: " + "; ".join(items)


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
    note = ("  (%s)" % m["note"]) if m.get("note") else ""
    out.write("%-14s %-52s %s | %s %s %s%s%s\n" % (
        who, m["id"], stats_text(m["base"]), stats_text(m["series"]),
        delta_text(m["delta_percent"]), m["verdict"], flag, note))


def factor_text(c):
    f = c["factor"]
    return "n/a" if f is None else "x%.2f" % f


def pair_text(c):
    """The slowdown of a copy whose ends do not match, in each kernel."""
    p = c.get("matched_over_mismatched")
    if p is None:
        return ""
    word = lambda f: "n/a" if f is None else "x%.2f" % f
    return "  matched/mismatched: base %s, series %s" % (word(p["base"]),
                                                          word(p["series"]))


def text_costs(doc, out):
    out.write("\nCost of the Device mappings (what the fix changes by its "
              "nature; reported, never judged; factor is how many times "
              "slower, +- is half the spread of each kernel):\n")
    if not doc["costs"]:
        out.write("  (no such measure in both kernels)\n")
    for c in doc["costs"]:
        out.write("%-52s %s | %s %s (+-%.3g, +-%.3g)%s\n" % (
            c["id"], stats_text(c["base"]), stats_text(c["series"]),
            factor_text(c), c["spread_base"] / 2, c["spread_series"] / 2,
            pair_text(c)))


def text_granted(doc, out):
    out.write("\nAttributes the module's mappings got (write-combining, "
              "uncacheable, as the kernel names them):\n")
    if not doc["granted"]:
        out.write("  (the module did not run)\n")
    for g in doc["granted"]:
        out.write("  %-6s pci%s reg%d keep %-3s wc %s, uc %s\n" % (
            g["side"], g["device"], g["bar"], g["keep"], g["wc"], g["uc"]))


def text_maps(doc, out):
    maps = doc["kernel_maps"]
    if maps["state"] != MAPS_COMPARED:
        out.write("\nkernel maps: not compared (%s)\n" % maps["reason"])
        return
    out.write("\nkernel maps: %d range(s) changed attribute; %d byte(s) in "
              "ranges not in both kernels' maps; %d byte(s) in ranges whose "
              "attribute differs between boots of one kernel, which are not "
              "judged\n" % (
                  len(maps["changes"]),
                  maps["only_base_bytes"] + maps["only_series_bytes"],
                  maps.get("unstable_bytes", 0)))
    for c in maps["changes"]:
        out.write("  0x%016x-0x%016x %s -> %s%s\n" % (
            c["start"], c["end"], c["from"], c["to"],
            "" if c["allowed"] else "  NOT ALLOWED"))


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
    text_costs(doc, out)
    text_granted(doc, out)
    text_maps(doc, out)


def main_devices(base_dirs, series_dirs, as_json, out, err, kept=False):
    """Compare two groups of boot directories; the exit status."""
    try:
        doc = build(base_dirs, series_dirs, kept)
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
