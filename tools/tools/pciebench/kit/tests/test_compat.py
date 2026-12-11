import contextlib
import io
import json
import os
import tempfile
import unittest

import kitpath


compare = kitpath.load("compare")
cc = kitpath.load("compatcompare")

SEL = {"domain": 0, "bus": 13, "slot": 0, "function": 0}
REG = 16


def row(rid, outcome, cls="same", memory_type="none"):
    return {"id": rid, "outcome": outcome, "memory_type": memory_type,
            "class": cls, "detail": ""}


def write_boot(directory, rows, run=True):
    os.makedirs(directory, exist_ok=True)
    doc = {"schema": {"name": "pciebench.compat"}, "counter": False,
           "bars": [{"device": SEL, "reg": REG, "length": 1 << 28,
                     "run": run, "why": "", "rows": rows}]}
    with open(os.path.join(directory, "compat.json"), "w") as f:
        json.dump(doc, f)


def run(argv):
    out = io.StringIO()
    rc = compare.main(argv, out)
    return rc, out.getvalue()


# What a stock kernel shows, and what the series' kernel must show the same.
def stock():
    return [row("map.ro.plain", "ok"),
            row("map.rw.fixed_excl", "ENOMEM"),
            row("load.unaligned8.ro", "served", memory_type="normal"),
            row("load.unaligned8.rw", "served", "until the EL0 fixup",
                "normal"),
            row("granted.rw.wc", "write-through (write-combining)",
                "granted word"),
            row("store.aligned.rw", "not run")]


class CompatCompareTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name

    def tearDown(self):
        self.tmp.cleanup()

    def boot(self, name, rows, **kw):
        path = os.path.join(self.root, name)
        write_boot(path, rows, **kw)
        return path

    def compat(self, base, series, *flags):
        return run(list(flags) + ["--compat"] + base + ["--"] + series)

    def series_rows(self, **changes):
        rows = {r["id"]: dict(r) for r in stock()}
        rows["load.unaligned8.rw"].update(outcome="sigbus",
                                          memory_type="device")
        rows["granted.rw.wc"].update(outcome="device-nGnRE-bulk")
        for rid, change in changes.items():
            rows[rid].update(change)
        return list(rows.values())

    def test_identical_but_the_named_rows_passes(self):
        a = self.boot("A", stock())
        n = self.boot("N", self.series_rows())
        rc, text = self.compat([a], [n])
        self.assertEqual(rc, 0, text)
        self.assertTrue(text.startswith("PASS"))
        self.assertIn("load.unaligned8.rw", text)
        self.assertIn("until the EL0 fixup", text)
        self.assertIn("granted.rw.wc", text)

    def test_a_read_only_row_that_differs_fails(self):
        a = self.boot("A", stock())
        n = self.boot("N", self.series_rows(**{
            "load.unaligned8.ro": {"outcome": "sigbus",
                                   "memory_type": "device"}}))
        rc, text = self.compat([a], [n])
        self.assertEqual(rc, 1)
        self.assertTrue(text.startswith("FAIL"))
        self.assertIn("load.unaligned8.ro", text)

    def test_an_errno_that_changed_fails(self):
        a = self.boot("A", stock())
        n = self.boot("N", self.series_rows(**{
            "map.rw.fixed_excl": {"outcome": "EEXIST"}}))
        rc, text = self.compat([a], [n])
        self.assertEqual(rc, 1)
        line = [l for l in text.splitlines() if "map.rw.fixed_excl" in l][0]
        self.assertRegex(line, r"ENOMEM\s+EEXIST")

    def test_a_row_not_run_on_a_side_is_not_compared(self):
        a = self.boot("A", stock())
        n = self.boot("N", self.series_rows(**{
            "store.aligned.rw": {"outcome": "ok"}}))
        rc, text = self.compat([a], [n], "--json")
        self.assertEqual(rc, 0)
        doc = json.loads(text)
        row_doc = [r for r in doc["rows"] if r["id"] == "store.aligned.rw"][0]
        self.assertEqual(row_doc["verdict"], "not compared")
        self.assertEqual(doc["status"], "pass")
        self.assertEqual(doc["schema"]["version"]["major"], 1)

    def test_a_writable_mapping_that_is_normal_fails_on_its_own(self):
        # The series kernel gave the mapping that a store went through Normal.
        a = self.boot("A", stock())
        n = self.boot("N", self.series_rows(**{
            "store.aligned.rw": {"outcome": "ok"},
            "load.unaligned8.rw": {"outcome": "served",
                                   "memory_type": "normal"}}))
        rc, text = self.compat([a], [n])
        self.assertEqual(rc, 1)
        self.assertIn("is Normal", text)
        self.assertIn("load.unaligned8.rw", text)

    def test_a_writable_mapping_that_is_device_passes(self):
        a = self.boot("A", stock())
        n = self.boot("N", self.series_rows(**{
            "store.aligned.rw": {"outcome": "ok"}}))
        rc, _ = self.compat([a], [n])
        self.assertEqual(rc, 0)

    def test_boots_that_disagree_are_not_judged(self):
        a = self.boot("A", stock())
        n1 = self.boot("N1", self.series_rows())
        n2 = self.boot("N2", self.series_rows(**{
            "map.ro.plain": {"outcome": "EBUSY"}}))
        rc, text = self.compat([a], [n1, n2], "--json")
        self.assertEqual(rc, 0)
        doc = json.loads(text)
        row_doc = [r for r in doc["rows"] if r["id"] == "map.ro.plain"][0]
        self.assertEqual(row_doc["verdict"], "not compared")
        self.assertEqual(doc["boots"], {"base": 1, "series": 2})

    def test_no_result_is_exit_two(self):
        rc, _ = self.compat([os.path.join(self.root, "none")],
                            [os.path.join(self.root, "none2")])
        self.assertEqual(rc, 2)

    def test_a_bar_run_on_one_side_only_has_nothing_to_compare(self):
        a = self.boot("A", stock(), run=False)
        n = self.boot("N", self.series_rows())
        rc, _ = self.compat([a], [n])
        self.assertEqual(rc, 2)

    def test_the_text_has_column_headers(self):
        a = self.boot("A", stock())
        n = self.boot("N", self.series_rows())
        rc, text = self.compat([a], [n])
        self.assertEqual(rc, 0, text)
        self.assertIn("device", text)
        self.assertIn("row", text)
        self.assertIn("base", text)
        self.assertIn("series", text)

    def test_a_document_without_bars_names_the_file(self):
        for body in ({"schema": {"name": "pciebench.compat"}},
                     ["bars"], {"bars": None}):
            path = os.path.join(self.root, "bad")
            os.makedirs(path, exist_ok=True)
            with open(os.path.join(path, "compat.json"), "w") as f:
                json.dump(body, f)
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                rc, _ = self.compat([path], [path])
            self.assertEqual(rc, 2)
            self.assertIn("compat.json", err.getvalue())


if __name__ == "__main__":
    unittest.main()
