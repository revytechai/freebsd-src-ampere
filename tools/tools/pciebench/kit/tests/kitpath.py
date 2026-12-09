"""Finds the modules of the kit for the tests, which run in isolated mode."""
import importlib
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
KIT = os.path.dirname(HERE)
PCIEBENCH = os.path.dirname(KIT)
SCHEMA_DIR = os.path.join(PCIEBENCH, "schema")
SEARCH = (HERE, KIT, os.path.join(PCIEBENCH, "tests"))


def load(name):
    """The module of the kit or of the checker with this name."""
    for directory in SEARCH:
        if directory not in sys.path:
            sys.path.insert(0, directory)
    return importlib.import_module(name)
