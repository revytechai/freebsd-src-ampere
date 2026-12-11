#!/usr/bin/env python3
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# The comparison of what applications see through the windows of the BARs under
# two kernels (compat.json of barcompat, see pciebench-compare(8)).  The base
# kernel is what applications were written against; the series' kernel must show
# them the same, row by row.  A row that differs is a failure, unless it is in
# the class of rows that the next change of the series makes identical (an
# unaligned access through a mapping that can write is refused until the kernel
# serves it for the program) or it is the word a field of the request returns,
# which the series documents as the attribute the mapping got.  A row that was
# not run on either side (a store is made only through a Device mapping) is
# not compared.  Independently of the base, one invariant must hold on the
# series' kernel itself: a mapping that a store went through is not of Normal
# memory.
import json
import os

SCHEMA_NAME = "pciebench.compat.compare"
SCHEMA_VERSION = {"string": "1.0.0", "major": 1, "minor": 0, "patch": 0}
COMPAT_FILE = "compat.json"

CLASS_SAME = "same"
CLASS_EL0_FIXUP = "until the EL0 fixup"
CLASS_GRANTED_WORD = "granted word"
OUTCOME_NOT_RUN = "not run"
OUTCOME_OK = "ok"
MEMTYPE_NORMAL = "normal"
UNSTABLE = "unstable"

VERDICT_IDENTICAL = "identical"
VERDICT_DIFFERENT = "different"
VERDICT_ALLOWED = "allowed"
VERDICT_NOT_COMPARED = "not compared"
STATUS_PASS = "pass"
STATUS_FAIL = "fail"
STATUS_NONE = "no_results"

EXIT_PASS = 0
EXIT_FAIL = 1
EXIT_NO_RESULTS = 2

# A store that was made, and the unaligned load through the same kind of
# mapping: when the first is ok, the second must not say Normal.
INVARIANTS = (
    ("store.aligned.rw", "load.unaligned8.rw"),
    ("mprotect.add.store", "mprotect.add.rw_unaligned"),
)


def read_json(path):
    with open(path) as f:
        return json.load(f)


def selector_text(sel):
    return "%d:%d:%d:%d" % (sel["domain"], sel["bus"], sel["slot"],
                            sel["function"])


def load_boot(directory):
    """{(selector, reg): {row id: row}} of the BARs that were run in one boot."""
    path = os.path.join(directory, COMPAT_FILE)
    if not os.path.isfile(path):
        raise FileNotFoundError("no %s in %s" % (COMPAT_FILE, directory))
    doc = read_json(path)
    if not isinstance(doc, dict) or not isinstance(doc.get("bars"), list):
        raise ValueError("no 'bars' in %s" % path)
    out = {}
    for bar in doc["bars"]:
        if bar["run"]:
            out[(selector_text(bar["device"]), bar["reg"])] = {
                r["id"]: r for r in bar["rows"]}
    return out


def consensus(boots):
    """One row per id over the boots of a kernel: the word they all gave, or
    UNSTABLE when they did not agree (that row is not judged)."""
    merged = {}
    for boot in boots:
        for bar, rows in boot.items():
            for rid, row in rows.items():
                merged.setdefault((bar, rid), []).append(row)
    out = {}
    for key, rows in merged.items():
        words = {r["outcome"] for r in rows}
        row = dict(rows[0])
        if len(words) > 1:
            row["outcome"] = UNSTABLE
        out[key] = row
    return out


def judge(base, series):
    """The verdict of one row that both kernels have."""
    if OUTCOME_NOT_RUN in (base["outcome"], series["outcome"]) or \
            UNSTABLE in (base["outcome"], series["outcome"]):
        return VERDICT_NOT_COMPARED
    if base["outcome"] == series["outcome"]:
        return VERDICT_IDENTICAL
    if series["class"] in (CLASS_EL0_FIXUP, CLASS_GRANTED_WORD):
        return VERDICT_ALLOWED
    return VERDICT_DIFFERENT


def violations(series):
    """The invariant rows of the series' kernel that break the rule."""
    out = []
    for (bar, rid), row in series.items():
        for stored, loaded in INVARIANTS:
            if rid != stored or row["outcome"] != OUTCOME_OK:
                continue
            other = series.get((bar, loaded))
            if other is not None and other["memory_type"] == MEMTYPE_NORMAL:
                out.append({"device": bar[0], "reg": bar[1], "row": loaded,
                            "stored_through": stored})
    return out


def compare_boots(base_dirs, series_dirs):
    base = consensus([load_boot(d) for d in base_dirs])
    series = consensus([load_boot(d) for d in series_dirs])
    rows = []
    for key in sorted(set(base) & set(series)):
        b, s = base[key], series[key]
        rows.append({"device": key[0][0], "reg": key[0][1], "id": key[1],
                     "class": s["class"], "base": b["outcome"],
                     "series": s["outcome"], "verdict": judge(b, s)})
    bad = violations(series)
    failed = any(r["verdict"] == VERDICT_DIFFERENT for r in rows) or bool(bad)
    return rows, bad, failed


def document(rows, bad, failed, base_n, series_n):
    return {"schema": {"name": SCHEMA_NAME, "version": SCHEMA_VERSION},
            "status": STATUS_FAIL if failed else STATUS_PASS,
            "boots": {"base": base_n, "series": series_n},
            "rows": rows, "violations": bad}


def text(rows, bad, failed, out):
    out.write("%s\n" % (STATUS_FAIL if failed else STATUS_PASS).upper())
    counts = {}
    for r in rows:
        counts[r["verdict"]] = counts.get(r["verdict"], 0) + 1
    out.write("rows: %s\n" % ", ".join("%d %s" % (n, v)
                                      for v, n in sorted(counts.items())))
    for title, wanted in (("Different (a failure)", VERDICT_DIFFERENT),
                          ("Differ, and may until the EL0 fixup or as the "
                           "granted word", VERDICT_ALLOWED)):
        picked = [r for r in rows if r["verdict"] == wanted]
        if not picked:
            continue
        out.write("\n%s:\n" % title)
        out.write("  %-22s %4s  %-34s %-14s %-14s %s\n" % (
            "device", "reg", "row", "base", "series", "class"))
        for r in picked:
            out.write("  %-22s %4d  %-34s %-14s %-14s %s\n" % (
                "pci%s" % r["device"], r["reg"], r["id"], r["base"],
                r["series"], r["class"]))
    if bad:
        out.write("\nA mapping that a store went through is Normal "
                  "(a failure):\n")
        out.write("  %-22s %4s  %-24s %s\n" % ("device", "reg", "row",
                                             "after"))
        for v in bad:
            out.write("  %-22s %4d  %-24s %s\n" % (
                "pci%s" % v["device"], v["reg"], v["row"],
                v["stored_through"]))


def main_compat(base_dirs, series_dirs, as_json, out, err):
    try:
        rows, bad, failed = compare_boots(base_dirs, series_dirs)
    except (OSError, KeyError, ValueError) as e:
        err.write("compare.py: %s\n" % e)
        return EXIT_NO_RESULTS
    if not rows:
        err.write("compare.py: no BAR was run under both kernels\n")
        return EXIT_NO_RESULTS
    if as_json:
        json.dump(document(rows, bad, failed, len(base_dirs),
                           len(series_dirs)), out)
        out.write("\n")
    else:
        text(rows, bad, failed, out)
    return EXIT_FAIL if failed else EXIT_PASS
