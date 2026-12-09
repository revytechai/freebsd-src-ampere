#!/usr/bin/env python3
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# Validate a JSON document against a pciebench schema.  The schemas use a small
# subset of JSON Schema (type, const, enum, properties, required,
# additionalProperties, items, minItems, minimum, oneOf, $ref to #/$defs), and
# this checks exactly that subset, so the test needs no package.  A keyword
# that is not in the subset fails the check rather than pass unchecked.
#
# usage: schema_check.py SCHEMA DOCUMENT   exit 0 valid, 1 invalid, 2 usage

import json
import sys

SUBSET = {"$schema", "$id", "$defs", "$ref", "title", "description", "type",
          "const", "enum", "properties", "required", "additionalProperties",
          "items", "minItems", "minimum", "oneOf"}
TYPES = {
    "object": lambda v: isinstance(v, dict),
    "array": lambda v: isinstance(v, list),
    "string": lambda v: isinstance(v, str),
    "boolean": lambda v: isinstance(v, bool),
    "integer": lambda v: isinstance(v, int) and not isinstance(v, bool),
    "number": lambda v: isinstance(v, (int, float)) and not isinstance(v, bool),
    "null": lambda v: v is None,
}


def check_scalar(schema, doc, path):
    """const, enum and minimum."""
    out = []
    if "const" in schema and (doc != schema["const"] or type(doc) is not type(schema["const"])):
        out.append("%s: not %r" % (path, schema["const"]))
    if "enum" in schema and doc not in schema["enum"]:
        out.append("%s: %r is not one of %r" % (path, doc, schema["enum"]))
    if "minimum" in schema and TYPES["number"](doc) and doc < schema["minimum"]:
        out.append("%s: below %r" % (path, schema["minimum"]))
    return out


def check_object(schema, doc, root, path):
    """required, properties and additionalProperties of an object."""
    out = []
    props = schema.get("properties", {})
    for name in schema.get("required", []):
        if name not in doc:
            out.append("%s: missing %s" % (path, name))
    for name, value in doc.items():
        if name in props:
            out += errors(props[name], value, root, "%s.%s" % (path, name))
        elif schema.get("additionalProperties", True) is False:
            out.append("%s: unexpected %s" % (path, name))
    return out


def check_array(schema, doc, root, path):
    """minItems and items of an array."""
    out = []
    if len(doc) < schema.get("minItems", 0):
        out.append("%s: fewer than %d items" % (path, schema["minItems"]))
    if "items" in schema:
        for i, item in enumerate(doc):
            out += errors(schema["items"], item, root, "%s[%d]" % (path, i))
    return out


def resolve(schema, root):
    """The node a local $ref points to."""
    node = root
    for part in schema["$ref"].lstrip("#/").split("/"):
        node = node[part]
    return node


def errors(schema, doc, root, path):
    out = ["%s: schema keyword %s is not checked" % (path, key)
           for key in schema if key not in SUBSET]
    if "$ref" in schema:
        return out + errors(resolve(schema, root), doc, root, path)
    if "type" in schema:
        want = schema["type"] if isinstance(schema["type"], list) else [schema["type"]]
        if not any(TYPES[t](doc) for t in want):
            return out + ["%s: not of type %s" % (path, want)]
    out += check_scalar(schema, doc, path)
    if "oneOf" in schema:
        ok = [s for s in schema["oneOf"] if not errors(s, doc, root, path)]
        if len(ok) != 1:
            out.append("%s: matches %d of the oneOf alternatives" % (path, len(ok)))
    if isinstance(doc, dict):
        out += check_object(schema, doc, root, path)
    if isinstance(doc, list):
        out += check_array(schema, doc, root, path)
    return out


def main():
    if len(sys.argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    with open(sys.argv[1]) as f:
        schema = json.load(f)
    with open(sys.argv[2]) as f:
        doc = json.load(f)
    found = errors(schema, doc, schema, "$")
    for line in found:
        print(line)
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
