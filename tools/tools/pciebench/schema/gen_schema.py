#!/usr/bin/env python3
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# Writes the two schemas of pciebench from one definition, so that the shared
# parts cannot drift apart.  The schemas in this directory are its output;
# tests/schema_test.sh runs it into a scratch directory and fails when the
# files here differ.
#
# usage: gen_schema.py OUTPUT-DIRECTORY

import json
import os
import sys

# The version of each document, as the tool writes it (pciebench.h).
RESULT_VERSION = "2.3.0"
LIST_VERSION = "1.1.0"
COMPARE_VERSION = "1.3.0"
DEVPERF_VERSION = "1.1.0"
COMPAT_VERSION = "1.1.0"
COMPAT_COMPARE_VERSION = "1.0.0"

# The words that a schema repeats.
TYPE_INTEGER = "integer"
TYPE_STRING = "string"
TYPE_BOOLEAN = "boolean"
KEY_VERSION = "version"
KEY_DEVICE = "device"
KEY_AVAILABLE = "available"
KEY_STRING = "string"

TYPE_NUMBER = "number"
KEY_SCHEMA = "$schema"
KEY_DEFS = "$defs"
SCHEMA_DIALECT = "https://json-schema.org/draft/2020-12/schema"
DIR_HIGHER = "higher_is_better"
DIR_LOWER = "lower_is_better"
DIR_NEUTRAL = "neutral"
VERDICT_SAME = "same"
VERDICT_FASTER = "faster"
VERDICT_SLOWER = "slower"
VERDICT_LOST = "lost"
VERDICT_NOT_COMPARED = "not compared"
UINT = {"type": TYPE_INTEGER, "minimum": 0}
STR = {"type": TYPE_STRING}
BOOL = {"type": TYPE_BOOLEAN}


def ref(name):
    return {"$ref": "#/$defs/" + name}


def const(value):
    return {"const": value}


def array(items, **extra):
    return {"type": "array", "items": items, **extra}


def obj(properties, required=None):
    return {"type": "object", "additionalProperties": False,
            "required": list(properties) if required is None else required,
            "properties": properties}


VERSION_OK = obj({KEY_STRING: STR, "major": UINT, "minor": UINT,
                  "patch": UINT, "suffix": STR},
                 [KEY_STRING, "major", "minor", "patch"])
VERSION_BAD = obj({KEY_STRING: STR,
                   KEY_AVAILABLE: const(False),
                   "reason": STR})
SELECTOR = obj({"domain": UINT, "bus": UINT, "slot": UINT, "function": UINT})
BAR = obj({"reg": UINT, "prefetchable": BOOL,
           "is64": BOOL, "enabled": BOOL,
           "length": UINT, "skipped": BOOL},
          ["reg", "prefetchable", "is64", "enabled", "length", "skipped"])
DEVICE = obj({"selector": ref("selector"), "vendor": UINT,
              KEY_DEVICE: UINT, "class": UINT, "subclass": UINT,
              "display": BOOL,
              "bars": array(ref("bar"))})
HOST = obj({"hostname": STR, "machine": STR,
            "os_release": STR,
            "kernel_ident": STR,
            "kernel_version": STR, "ncpu": UINT})
NUMBER = {"type": [TYPE_NUMBER, "null"]}
ROLE = {"enum": ["probe", "control"]}
MEASURE_HEAD = {"id": STR, "title": STR, "role": ROLE}
MEASURE_YES = obj({**MEASURE_HEAD, KEY_AVAILABLE: const(True),
                   "unit": STR,
                   "direction": {"enum": [DIR_HIGHER, DIR_LOWER]},
                   "median": NUMBER, "min": NUMBER, "max": NUMBER,
                   "spread": NUMBER,
                   "values": array(NUMBER, minItems=1),
                   "failed_runs": UINT, "last_failure": STR},
                  ["id", "title", "role", KEY_AVAILABLE, "unit", "direction",
                   "median", "min", "max", "spread", "values"])
MEASURE_NO = obj({**MEASURE_HEAD, KEY_AVAILABLE: const(False),
                  "reason_code": {"enum": ["none", "no device",
                                           "map refused", "not readable",
                                           "too small", "skipped", "error",
                                           "not cold", "not writable",
                                           "faulted"]},
                  "reason": STR})
COMMON_DEFS = {KEY_VERSION: {"oneOf": [VERSION_OK, VERSION_BAD]},
               "selector": SELECTOR, "bar": BAR, KEY_DEVICE: DEVICE,
               "host": HOST}


# Top-level members a document may leave out (added after 1.0).
OPTIONAL_TOP = ("dropped_values",)


def head(name, tool="pciebench"):
    return {
        "schema": obj({"name": const(name),
                       KEY_VERSION: ref(KEY_VERSION)}),
        "tool": obj({"name": const(tool),
                     KEY_VERSION: ref(KEY_VERSION)}),
        "host": ref("host"),
        "started": STR,
    }


def document(name, version, description, properties, extra_defs,
             tool="pciebench"):
    props = {**head(name, tool), **properties}
    doc = {KEY_SCHEMA: SCHEMA_DIALECT,
           "$id": "%s/%s" % (name, version),
           "title": "%s %s" % (name, version),
           "description": description + "  Additive changes bump the minor "
           "version; any other change is a new major version.",
           "type": "object", "additionalProperties": False,
           "required": [k for k in props if k not in OPTIONAL_TOP],
           "properties": props,
           KEY_DEFS: {**COMMON_DEFS, **extra_defs}}
    return doc


DEVICES = {"devices": array(ref(KEY_DEVICE))}
RESULT = document(
    "pciebench.result", RESULT_VERSION, "The result of a pciebench run.",
    {"runs": {"type": TYPE_INTEGER, "minimum": 1},
     "dropped_values": UINT,
     "options": obj({
         "min_bar_size_bytes": UINT,
         "bar_span_bytes": UINT, "random_loads": UINT, "cfg_passes": UINT,
         "ram_bytes": UINT, "ram_copies": UINT, "exec_count": UINT}),
     **DEVICES,
     "measures": array(ref("measure")),
     "mappings": array(obj({
         KEY_DEVICE: ref("selector"), "reg": UINT,
         "asked": STR, "access": {"enum": ["read-only", "read-write"]},
         "asked_value": UINT,
         "granted": STR, "granted_value": UINT},
         [KEY_DEVICE, "reg", "asked", "asked_value", "granted",
          "granted_value"])),
     "sysctls": array(obj({
         "name": STR,
         "kind": {"enum": ["u64", "bool", TYPE_STRING]},
         "available": BOOL,
         "values": array({"type": [TYPE_INTEGER, TYPE_BOOLEAN, TYPE_STRING]})})),
     },
    {"measure": {"oneOf": [MEASURE_YES, MEASURE_NO]}})
LIST = document("pciebench.list", LIST_VERSION,
                "The devices that pciebench --list --json prints.", DEVICES,
                {})


COMPAT_CLASSES = {"enum": ["same", "until the EL0 fixup", "granted word"]}
COMPAT_ROW = obj({"id": STR, "outcome": STR,
                  "memory_type": {"enum": ["none", "normal", "device"]},
                  "class": COMPAT_CLASSES, "detail": STR})
COMPAT_BAR = obj({KEY_DEVICE: ref("selector"), "reg": UINT, "length": UINT,
                  "run": BOOL, "why": STR, "rows": array(ref("compat_row"))})
COMPAT = document(
    "pciebench.compat", COMPAT_VERSION, "What an application sees through the "
    "windows of the BARs, as barcompat --json prints it, row by row.",
    {"counter": BOOL, "bars": array(ref("compat_bar"))},
    {"compat_row": COMPAT_ROW, "compat_bar": COMPAT_BAR}, tool="barcompat")

COMPAT_VERDICTS = {"enum": ["identical", "different", "allowed",
                            VERDICT_NOT_COMPARED]}
COMPAT_COMPARE = {
    KEY_SCHEMA: SCHEMA_DIALECT,
    "$id": "pciebench.compat.compare/" + COMPAT_COMPARE_VERSION,
    "title": "pciebench.compat.compare " + COMPAT_COMPARE_VERSION,
    "description": "The comparison of what applications see under two "
    "kernels that compare.py --compat --json prints.  Additive changes bump "
    "the minor version; any other change is a new major version.",
    "type": "object", "additionalProperties": False,
    "required": ["schema", "status", "boots", "rows", "violations"],
    "properties": {
        "schema": obj({"name": const("pciebench.compat.compare"),
                       KEY_VERSION: ref(KEY_VERSION)}),
        "status": {"enum": ["pass", "fail"]},
        "boots": obj({"base": UINT, "series": UINT}),
        "rows": array(obj({"device": STR, "reg": UINT, "id": STR,
                           "class": COMPAT_CLASSES, "base": STR,
                           "series": STR, "verdict": COMPAT_VERDICTS})),
        "violations": array(obj({"device": STR, "reg": UINT, "row": STR,
                                 "stored_through": STR}))},
    KEY_DEFS: {KEY_VERSION: {"oneOf": [VERSION_OK, VERSION_BAD]}}}


DIRECTIONS = {"enum": [DIR_HIGHER, DIR_LOWER, DIR_NEUTRAL]}
NUMBER_ONLY = {"type": TYPE_NUMBER}
SIDE = obj({"median": NUMBER_ONLY, "within": NUMBER_ONLY,
            "across": NUMBER_ONLY, "spread": NUMBER_ONLY,
            "boots": {"type": TYPE_INTEGER, "minimum": 1}, "unit": STR,
            "direction": DIRECTIONS, "role": ROLE})
MEASURE_CLASSES = {"enum": ["unchanged_by_fix", "changed_by_fix"]}
COMPARED = obj({"id": STR, "class": MEASURE_CLASSES, "unit": STR,
                "direction": DIRECTIONS,
                "role": ROLE, "base": ref("side"),
                "series": {"oneOf": [ref("side"), {"type": "null"}]},
                "delta_percent": NUMBER,
                "verdict": {"enum": [VERDICT_SAME, VERDICT_FASTER,
                                     VERDICT_SLOWER, "changed", VERDICT_LOST,
                                     "not judged"]},
                "note": STR},
               ["id", "unit", "direction", "role", "base", "series",
                "delta_percent", "verdict"])
COST = obj({"id": STR, "class": MEASURE_CLASSES, "unit": STR,
            "direction": DIRECTIONS, "base": ref("side"),
            "series": ref("side"), "spread_base": NUMBER_ONLY,
            "spread_series": NUMBER_ONLY, "factor": NUMBER,
            "delta_percent": NUMBER,
            "verdict": {"enum": [VERDICT_SAME, VERDICT_FASTER, VERDICT_SLOWER,
                                 "changed"]},
            "matched_over_mismatched": obj({"base": NUMBER,
                                            "series": NUMBER})},
           ["id", "class", "unit", "direction", "base", "series",
            "spread_base", "spread_series", "factor", "delta_percent",
            "verdict"])
GRANTED = obj({"side": {"enum": ["base", "series"]}, "device": STR,
               "bar": UINT, "keep": {"enum": ["off", "on"]}, "wc": STR,
               "uc": STR})
MAP_CHANGE = obj({"start": UINT, "end": UINT, "from": STR, "to": STR,
                  "allowed": BOOL})
KERNEL_MAPS = obj({"state": {"enum": ["compared", VERDICT_NOT_COMPARED]},
                   "changes": array(MAP_CHANGE),
                   "only_base_bytes": UINT, "only_series_bytes": UINT,
                   "unstable_bytes": UINT,
                   "reason": STR},
                  ["state", "changes", "only_base_bytes",
                   "only_series_bytes"])
COMPARED_DEVICE = obj({
    "selector": STR,
    "state": {"enum": ["both", "only under the base", "only under the series",
                       "identity changed"]},
    "identity_base": {"type": ["string", "null"]},
    "identity_series": {"type": ["string", "null"]},
    "verdict": {"enum": [VERDICT_SAME, VERDICT_FASTER, VERDICT_SLOWER,
                         VERDICT_LOST, VERDICT_NOT_COMPARED]},
    "measures": array(ref("compared"))})
COMPARE = {
    KEY_SCHEMA: SCHEMA_DIALECT,
    "$id": "pciebench.compare.devices/" + COMPARE_VERSION,
    "title": "pciebench.compare.devices " + COMPARE_VERSION,
    "description": "The comparison of two kernels device by device that "
    "compare.py --json prints.  Additive changes bump the minor version; any "
    "other change is a new major version.",
    "type": "object", "additionalProperties": False,
    "required": ["schema", "status", "boots", "devices", "controls"],
    "properties": {
        "schema": obj({"name": const("pciebench.compare.devices"),
                       KEY_VERSION: ref(KEY_VERSION)}),
        "status": {"enum": ["pass", "fail", "no_device_in_both"]},
        "mode": {"enum": ["fix", "kept"]},
        "costs": array(ref("cost")),
        "kernel_maps": ref("kernel_maps"),
        "granted": array(GRANTED),
        "kept_missing": array(STR),
        "copy_fixups": array(obj({"id": STR, "median": NUMBER_ONLY})),
        "boots": obj({"base": UINT, "series": UINT}),
        "devices": array(ref("compared_device")),
        "controls": array(ref("compared"))},
    KEY_DEFS: {KEY_VERSION: {"oneOf": [VERSION_OK, VERSION_BAD]},
              "side": SIDE, "compared": COMPARED, "cost": COST,
              "kernel_maps": KERNEL_MAPS,
              "compared_device": COMPARED_DEVICE}}


DEVPERF_YES = obj({**MEASURE_HEAD, KEY_AVAILABLE: const(True), "unit": STR,
                   "direction": DIRECTIONS, "median": NUMBER, "min": NUMBER,
                   "max": NUMBER, "spread": NUMBER,
                   "values": array(NUMBER, minItems=1)})
DEVPERF_NO = obj({**MEASURE_HEAD, KEY_AVAILABLE: const(False),
                  "reason_code": {"enum": ["not measured", "error"]},
                  "reason": STR})
DEVPERF_DEVICE = obj({
    "selector": ref("selector"), "vendor": UINT, KEY_DEVICE: UINT,
    "class": UINT, "subclass": UINT,
    "kind": {"enum": ["nvme", "network", "usb", "gpu", "other"]},
    "driver": STR, "unit": UINT, "vfs_configured": UINT,
    "vfs_supported": UINT, "workloads": array(STR),
    "facts": {"type": "object"}, "notes": array(STR),
    "measures": array(ref("measure")), "raw": {"type": "object"}})
DEVPERF = {
    KEY_SCHEMA: SCHEMA_DIALECT,
    "$id": "pciebench.devperf/" + DEVPERF_VERSION,
    "title": "pciebench.devperf " + DEVPERF_VERSION,
    "description": "The plan or the result of devperf --json: read-only "
    "workloads for the storage, network and USB devices.  Additive changes "
    "bump the minor version; any other change is a new major version.",
    "type": "object", "additionalProperties": False,
    "required": ["schema", "tool", "mode", "started", "iperf3", "devices",
                 "pairs"],
    "properties": {
        "schema": obj({"name": const("pciebench.devperf"),
                       KEY_VERSION: ref(KEY_VERSION)}),
        "tool": obj({"name": const("devperf"), KEY_VERSION: ref(KEY_VERSION)}),
        "mode": {"enum": ["plan", "run"]}, "started": STR, "iperf3": STR,
        "devices": array(ref(KEY_DEVICE)),
        "pairs": array(obj({"ports": array(STR, minItems=2)})),
        "console": obj({"workloads": array(STR),
                        "measures": array(ref("measure"))})},
    KEY_DEFS: {KEY_VERSION: {"oneOf": [VERSION_OK, VERSION_BAD]},
              "selector": SELECTOR, KEY_DEVICE: DEVPERF_DEVICE,
              "measure": {"oneOf": [DEVPERF_YES, DEVPERF_NO]}}}


def main():
    if len(sys.argv) != 2:
        print("usage: gen_schema.py OUTPUT-DIRECTORY", file=sys.stderr)
        return 2
    os.makedirs(sys.argv[1], exist_ok=True)
    for name, doc in (("pciebench.result", RESULT), ("pciebench.list", LIST),
                      ("pciebench.compare.devices", COMPARE),
                      ("pciebench.devperf", DEVPERF),
                      ("pciebench.compat", COMPAT),
                      ("pciebench.compat.compare", COMPAT_COMPARE)):
        with open(os.path.join(sys.argv[1], name + ".schema.json"), "w") as f:
            json.dump(doc, f, indent=2)
            f.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
