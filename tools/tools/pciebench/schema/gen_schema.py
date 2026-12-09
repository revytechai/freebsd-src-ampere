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
RESULT_VERSION = "1.2.0"
LIST_VERSION = "1.1.0"

# The words that a schema repeats.
TYPE_INTEGER = "integer"
TYPE_STRING = "string"
TYPE_BOOLEAN = "boolean"
KEY_VERSION = "version"
KEY_DEVICE = "device"
KEY_AVAILABLE = "available"
KEY_STRING = "string"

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
NUMBER = {"type": ["number", "null"]}
ROLE = {"enum": ["probe", "control"]}
MEASURE_HEAD = {"id": STR, "title": STR, "role": ROLE}
MEASURE_YES = obj({**MEASURE_HEAD, KEY_AVAILABLE: const(True),
                   "unit": STR,
                   "direction": {"enum": ["higher_is_better",
                                          "lower_is_better"]},
                   "median": NUMBER, "min": NUMBER, "max": NUMBER,
                   "spread": NUMBER,
                   "values": array(NUMBER, minItems=1),
                   "failed_runs": UINT, "last_failure": STR},
                  ["id", "title", "role", KEY_AVAILABLE, "unit", "direction",
                   "median", "min", "max", "spread", "values"])
MEASURE_NO = obj({**MEASURE_HEAD, KEY_AVAILABLE: const(False),
                  "reason_code": {"enum": ["none", "no device",
                                           "map refused", "not readable",
                                           "too small", "skipped", "error"]},
                  "reason": STR})
COMMON_DEFS = {KEY_VERSION: {"oneOf": [VERSION_OK, VERSION_BAD]},
               "selector": SELECTOR, "bar": BAR, KEY_DEVICE: DEVICE,
               "host": HOST}


# Top-level members a document may leave out (added after 1.0).
OPTIONAL_TOP = ("dropped_values",)


def head(name):
    return {
        "schema": obj({"name": const(name),
                       KEY_VERSION: ref(KEY_VERSION)}),
        "tool": obj({"name": const("pciebench"),
                     KEY_VERSION: ref(KEY_VERSION)}),
        "host": ref("host"),
        "started": STR,
    }


def document(name, version, description, properties, extra_defs):
    props = {**head(name), **properties}
    doc = {"$schema": "https://json-schema.org/draft/2020-12/schema",
           "$id": "%s/%s" % (name, version),
           "title": "%s %s" % (name, version),
           "description": description + "  Additive changes bump the minor "
           "version; any other change is a new major version.",
           "type": "object", "additionalProperties": False,
           "required": [k for k in props if k not in OPTIONAL_TOP],
           "properties": props,
           "$defs": {**COMMON_DEFS, **extra_defs}}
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
         "asked": STR, "asked_value": UINT,
         "granted": STR, "granted_value": UINT})),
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


def main():
    if len(sys.argv) != 2:
        print("usage: gen_schema.py OUTPUT-DIRECTORY", file=sys.stderr)
        return 2
    os.makedirs(sys.argv[1], exist_ok=True)
    for name, doc in (("pciebench.result", RESULT), ("pciebench.list", LIST)):
        with open(os.path.join(sys.argv[1], name + ".schema.json"), "w") as f:
            json.dump(doc, f, indent=2)
            f.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
