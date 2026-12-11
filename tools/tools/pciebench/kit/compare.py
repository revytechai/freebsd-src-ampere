#!/usr/bin/env python3
# Compare the result directories of run_perf.py, the first being the baseline.
#
#   compare.py DIR [DIR ...] [--json]
#
# One directory prints its summary.  Two or three print, for every measure of
# pciebench and every key of the kernel module, the median of each directory
# and the difference from the first, with a * where the difference is larger
# than the spread: the larger of the two spreads, where the spread of a
# measure is the range (largest value less the smallest) of its runs.  A
# difference of exactly the spread is not told apart.  The word beside it says
# better or worse by the direction of the measure.  Exit 0, or 2 for a
# directory with no results.
#
#   compare.py [--json] [--kept] BASE-DIR... -- SERIES-DIR...
#
# Device by device (devcompare.py): the first line is PASS or FAIL, the exit
# status is 0 for a pass, 1 when a device that worked under both kernels is
# slower beyond the spread on a measure that the fix does not change, or a
# range of the kernel maps changed attribute that was not asked as
# write-combining or uncacheable, 2 for no results or no device in both.  What
# the fix changes by its nature (first-pass reads, stores into windows,
# unaligned accesses, the console) is a table of costs, never a verdict.  With
# --kept the series is judged on its figures taken with the ranges of the BARs
# kept (the attributes that were asked for), on every measure.
#
#   compare.py [--json] --compat BASE-DIR... -- SERIES-DIR...
#
# What applications see through the windows of the BARs (compat.json of
# barcompat), row by row, the base kernel being what they were written against:
# PASS when every row is identical, but the rows that a series may change for
# now (see compatcompare.py), and no mapping that a store went through is of
# Normal memory; FAIL otherwise.  Exit 0, 1, or 2 for no results.
import json
import os
import sys

import compatcompare
import devcompare

USAGE = ("usage: compare.py DIR [DIR ...] [--json]\n"
         "       compare.py [--json] [--kept] BASE-DIR... -- SERIES-DIR...\n"
         "       compare.py [--json] --compat BASE-DIR... -- SERIES-DIR...\n")
GROUP_SEPARATOR = "--"
SCHEMA_NAME = "pciebench.compare"
SCHEMA_VERSION = {"string": "1.0.0", "major": 1, "minor": 0, "patch": 0}
FLAG_KEPT = "--kept"
FLAG_COMPAT = "--compat"
FLAG_JSON = "--json"
NEUTRAL = devcompare.NEUTRAL
STATE_OK = "ok"
STATE_UNAVAILABLE = "unavailable"
STATE_MISSING = "missing"


def entry_ok(median, spread, unit, direction, role):
    return {"state": STATE_OK, "median": median, "spread": spread,
            "unit": unit, "direction": direction, "role": role}


read_json = devcompare.read_json


def pciebench_entries(doc):
    out = {}
    for m in doc["measures"]:
        if m["available"]:
            out[m["id"]] = entry_ok(m["median"], m["spread"], m["unit"],
                                    m["direction"], m["role"])
        else:
            out[m["id"]] = {"state": STATE_UNAVAILABLE,
                            "reason": m["reason_code"], "role": m["role"]}
    return out


def kmod_entries(doc):
    """Median and spread, over the runs, of each key of each probed BAR."""
    return {mid: entry_ok(e["median"], e["spread"], e["unit"], e["direction"],
                          e["role"])
            for mid, e in devcompare.kmod_entries(doc).items()}


def load_directory(path):
    p = os.path.join(path, "pciebench.json")
    if not os.path.isfile(p):
        raise FileNotFoundError("no pciebench.json in %s" % path)
    label = os.path.basename(os.path.normpath(path))
    meta = os.path.join(path, "meta.json")
    if os.path.isfile(meta):
        label = read_json(meta).get("label") or label
    entries = pciebench_entries(read_json(p))
    k = os.path.join(path, "kmod.json")
    if os.path.isfile(k):
        entries.update(kmod_entries(read_json(k)))
    return label, entries


# The words of the older table for the verdicts that the judge gives.
LEGACY_WORDS = {devcompare.VERDICT_SAME: "same",
                devcompare.VERDICT_FASTER: "better",
                devcompare.VERDICT_SLOWER: "worse",
                devcompare.VERDICT_CHANGED: "changed"}


def compare_entry(base, other):
    """The delta and the verdict of other against base; both are state ok."""
    delta, verdict = devcompare.judge(base, other)
    return (delta, verdict != devcompare.VERDICT_SAME,
            LEGACY_WORDS[verdict])


def first_ok(mid, loaded):
    """The first directory's entry of this measure that has a value."""
    for _, entries in loaded:
        if entries.get(mid, {}).get("state") == STATE_OK:
            return entries[mid]
    return {}


def row_entry(i, label, entries, mid, base):
    e = dict(entries.get(mid, {"state": STATE_MISSING}))
    e["label"] = label
    e["delta_percent"] = None
    e["significant"] = False
    e["verdict"] = None
    if (i > 0 and e["state"] == STATE_OK and base is not None and
            base["state"] == STATE_OK):
        e["delta_percent"], e["significant"], e["verdict"] = \
            compare_entry(base, e)
    return e


def build_rows(loaded):
    order = list(dict.fromkeys(mid for _, entries in loaded for mid in entries))
    rows = []
    for mid in order:
        base = loaded[0][1].get(mid)
        proto = first_ok(mid, loaded)
        row_entries = [row_entry(i, label, entries, mid, base)
                       for i, (label, entries) in enumerate(loaded)]
        rows.append({"id": mid, "unit": proto.get("unit", ""),
                     "direction": proto.get("direction", NEUTRAL),
                     "role": proto.get("role", "probe"),
                     "entries": row_entries})
    return rows


def format_entry(e, first):
    if e["state"] == STATE_MISSING:
        return "missing"
    if e["state"] == STATE_UNAVAILABLE:
        return e["reason"]
    text = "%.6g (+-%.3g)" % (e["median"], e["spread"] / 2)
    if first:
        return text
    if e["verdict"] is None:
        return text + " n/a"
    delta = "n/a" if e["delta_percent"] is None else "%+.1f%%" % e["delta_percent"]
    flag = " *" if e["significant"] else ""
    return "%s %s%s %s" % (text, delta, flag, e["verdict"])


ID_WIDTH = 56


def print_table(rows, labels, out):
    """One line per measure: the id, then a cell for each directory."""
    out.write("Baseline: %s.  Each cell is the median (+- half the spread of "
              "the runs); the others add the difference from the baseline, a "
              "* when it is larger than the spread, and better or worse by "
              "the direction of the measure.  Controls must not move.\n\n"
              % labels[0])
    out.write("%-*s  %s\n" % (ID_WIDTH, "measure", "  |  ".join(labels)))
    for row in rows:
        parts = [format_entry(e, i == 0) for i, e in enumerate(row["entries"])]
        mark = " (control)" if row["role"] == "control" else ""
        out.write("%-*s  %s\n" % (ID_WIDTH, row["id"] + mark,
                                   "  |  ".join(parts)))


def print_json(rows, labels, out):
    doc = {"schema": {"name": SCHEMA_NAME, "version": SCHEMA_VERSION},
           "labels": labels, "rows": rows}
    json.dump(doc, out)
    out.write("\n")


def main_groups(argv, out):
    """compare.py [--json] BASE-DIR... -- SERIES-DIR...: device by device."""
    sep = argv.index(GROUP_SEPARATOR)
    head, series = argv[:sep], argv[sep + 1:]
    flags = [a for a in head if a.startswith("--")]
    base = [a for a in head if not a.startswith("--")]
    if (not base or not series or
            any(f not in (FLAG_JSON, FLAG_KEPT, FLAG_COMPAT) for f in flags) or
            (FLAG_COMPAT in flags and FLAG_KEPT in flags) or
            any(a.startswith("--") for a in series)):
        sys.stderr.write(USAGE)
        return 2
    if FLAG_COMPAT in flags:
        return compatcompare.main_compat(base, series, FLAG_JSON in flags,
                                         out, sys.stderr)
    return devcompare.main_devices(base, series, FLAG_JSON in flags, out,
                                   sys.stderr, FLAG_KEPT in flags)


def main(argv, out):
    if GROUP_SEPARATOR in argv:
        return main_groups(argv, out)
    args = [a for a in argv if not a.startswith("--")]
    flags = [a for a in argv if a.startswith("--")]
    if not args or any(f != "--json" for f in flags):
        sys.stderr.write(USAGE)
        return 2
    try:
        loaded = [load_directory(d) for d in args]
    except (OSError, KeyError, ValueError) as e:
        sys.stderr.write("compare.py: %s\n" % e)
        return 2
    labels = [lab for lab, _ in loaded]
    rows = build_rows(loaded)
    if "--json" in flags:
        print_json(rows, labels, out)
    else:
        print_table(rows, labels, out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:], sys.stdout))
