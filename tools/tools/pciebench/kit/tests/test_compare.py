import io
import json
import os
import tempfile
import unittest

import kitpath


compare = kitpath.load("compare")
fx = kitpath.load("fixtures")


def run(argv):
    out = io.StringIO()
    rc = compare.main(argv, out)
    return rc, out.getvalue()


class CompareTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name

    def tearDown(self):
        self.tmp.cleanup()

    def dirs(self, *specs):
        paths = []
        for name, measures, kmod in specs:
            p = os.path.join(self.root, name)
            fx.write_result(p, name, measures, kmod=kmod)
            paths.append(p)
        return paths

    def test_delta_and_significance(self):
        a, b = self.dirs(
            ("A", [fx.measure("bar.x.wc.stream_bw", 1000, 20)], None),
            ("B", [fx.measure("bar.x.wc.stream_bw", 400, 10)], None))
        rc, text = run([a, b])
        self.assertEqual(rc, 0)
        self.assertIn("-60.0%", text)
        line = [l for l in text.splitlines() if "bar.x.wc.stream_bw" in l][0]
        self.assertIn("worse", line)
        self.assertIn("*", line)

    def test_inside_the_spread_is_not_significant(self):
        a, b = self.dirs(
            ("A", [fx.measure("ram.copy", 1000, 100, role="control")], None),
            ("B", [fx.measure("ram.copy", 1040, 30, role="control")], None))
        rc, text = run([a, b])
        line = [l for l in text.splitlines() if "ram.copy" in l][0]
        self.assertNotIn("*", line)
        self.assertIn("+4.0%", line)

    def test_difference_equal_to_the_spread_is_not_significant(self):
        # Larger than the spread is the rule: equal is not.
        a, b = self.dirs(
            ("A", [fx.measure("m", 100, 10)], None),
            ("B", [fx.measure("m", 110, 10)], None))
        rc, text = run([a, b])
        line = [l for l in text.splitlines() if l.lstrip().startswith("m ")][0]
        self.assertNotIn("*", line)

    def test_lower_is_better_reads_the_other_way(self):
        a, b = self.dirs(
            ("A", [fx.measure("lat", 100, 5, unit="ns",
                              direction="lower_is_better")], None),
            ("B", [fx.measure("lat", 300, 5, unit="ns",
                              direction="lower_is_better")], None))
        rc, text = run([a, b])
        line = [l for l in text.splitlines() if l.lstrip().startswith("lat ")][0]
        self.assertIn("+200.0%", line)
        self.assertIn("worse", line)

    def test_three_directories_compare_to_the_first(self):
        a, b, c = self.dirs(
            ("A", [fx.measure("m", 100, 1)], None),
            ("B", [fx.measure("m", 50, 1)], None),
            ("C", [fx.measure("m", 100, 1)], None))
        rc, text = run([a, b, c])
        line = [l for l in text.splitlines() if l.lstrip().startswith("m ")][0]
        self.assertIn("-50.0%", line)
        self.assertIn("+0.0%", line)

    def test_unavailable_and_missing_say_so(self):
        a, b = self.dirs(
            ("A", [fx.measure("m", 100, 1), fx.measure("only_a", 5, 1)], None),
            ("B", [fx.unavailable("m", "map refused")], None))
        rc, text = run([a, b])
        mline = [l for l in text.splitlines() if l.lstrip().startswith("m ")][0]
        self.assertIn("map refused", mline)
        aline = [l for l in text.splitlines() if "only_a" in l][0]
        self.assertIn("missing", aline)

    def test_zero_baseline_does_not_divide(self):
        a, b = self.dirs(
            ("A", [fx.measure("m", 0, 0)], None),
            ("B", [fx.measure("m", 5, 0)], None))
        rc, text = run([a, b])
        self.assertEqual(rc, 0)
        line = [l for l in text.splitlines() if l.lstrip().startswith("m ")][0]
        self.assertIn("n/a", line)

    def test_kmod_keys_use_the_median_and_spread_of_the_runs(self):
        ka = fx.kmod_doc({("0:12:3:0", 16, "aligned"): [
            {"wc_stream_kibps": "1000", "wc_map_ps": "500", "status": "ok"},
            {"wc_stream_kibps": "1100", "wc_map_ps": "510", "status": "ok"},
            {"wc_stream_kibps": "900", "wc_map_ps": "490", "status": "ok"}]})
        kb = fx.kmod_doc({("0:12:3:0", 16, "aligned"): [
            {"wc_stream_kibps": "300", "wc_map_ps": "900", "status": "ok"},
            {"wc_stream_kibps": "310", "wc_map_ps": "910", "status": "ok"},
            {"wc_stream_kibps": "290", "wc_map_ps": "890", "status": "ok"}]})
        a, b = self.dirs(("A", [], ka), ("B", [], kb))
        rc, text = run([a, b])
        line = [l for l in text.splitlines()
                if "kmod.0:12:3:0.reg16.wc_stream_kibps" in l][0]
        self.assertIn("-70.0%", line)
        self.assertIn("worse", line)
        pline = [l for l in text.splitlines()
                 if "kmod.0:12:3:0.reg16.wc_map_ps" in l][0]
        self.assertIn("worse", pline)

    def test_rows_not_run_for_want_of_the_fixup_are_not_compared(self):
        # A kernel without the alignment fixup did not make the misaligned
        # accesses: their rows are 0 in the module, and 0 is not a rate.
        def doc(present):
            return fx.kmod_doc({
                ("0:12:3:0", 16, "aligned"): [
                    {"wc_stream_kibps": "1000", "misaligned_ok": present,
                     "copy_toio_matched_kibps": "900",
                     "copy_toio_mismatched_kibps": "0",
                     "copy_fixups_mismatched": "0"}],
                ("0:12:3:0", 16, "unaligned"): [
                    {"wc_unaligned_ps": "0", "wc_unaligned_fixups": "0",
                     "misaligned_ok": present}]})
        a, b = self.dirs(("A", [], doc("0")), ("B", [], doc("0")))
        rc, text = run([a, b])
        self.assertIn("kmod.0:12:3:0.reg16.copy_toio_matched_kibps", text)
        for key in ("copy_toio_mismatched_kibps", "copy_fixups_mismatched",
                    "wc_unaligned_ps", "wc_unaligned_fixups"):
            self.assertNotIn("reg16." + key, text)
        a, b = self.dirs(("A", [], doc("1")), ("B", [], doc("1")))
        rc, text = run([a, b])
        self.assertIn("reg16.copy_toio_mismatched_kibps", text)

    def test_the_passes_of_the_module_are_measures_of_their_own(self):
        keys = ("wc_stream_first_kibps", "wc_stream_second_kibps",
                "uc_stream_first_kibps", "uc_stream_second_kibps")

        def doc(first, second):
            runs = [dict({k: str(first if "first" in k else second)
                          for k in keys}, status="ok", wc_granted="unknown")
                    for _ in range(3)]
            return fx.kmod_doc({("0:12:3:0", 16, "aligned"): runs})
        a, b = self.dirs(("A", [], doc(1000, 3000)), ("B", [], doc(500, 3000)))
        rc, text = run([a, b])
        for k in keys:
            self.assertIn("kmod.0:12:3:0.reg16." + k, text)
        line = [l for l in text.splitlines()
                if "kmod.0:12:3:0.reg16.wc_stream_first_kibps" in l][0]
        self.assertIn("-50.0%", line)
        # the granted attribute is a word, not a measure
        self.assertNotIn("wc_granted", text)

    def test_json_output_has_the_deltas(self):
        a, b = self.dirs(
            ("A", [fx.measure("m", 100, 1)], None),
            ("B", [fx.measure("m", 50, 1)], None))
        rc, text = run(["--json", a, b])
        doc = json.loads(text)
        row = [r for r in doc["rows"] if r["id"] == "m"][0]
        self.assertEqual(row["entries"][1]["delta_percent"], -50.0)
        self.assertTrue(row["entries"][1]["significant"])
        self.assertEqual(row["entries"][1]["verdict"], "worse")
        self.assertEqual(doc["schema"]["version"]["major"], 1)

    def test_one_directory_is_a_summary(self):
        (a,) = self.dirs(("A", [fx.measure("m", 100, 4)], None))
        rc, text = run([a])
        self.assertEqual(rc, 0)
        self.assertIn("100", text)

    def test_a_directory_without_results_is_an_error(self):
        empty = os.path.join(self.root, "empty")
        os.makedirs(empty)
        (a,) = self.dirs(("A", [fx.measure("m", 1, 1)], None))
        rc, text = run([a, empty])
        self.assertEqual(rc, 2)


if __name__ == "__main__":
    unittest.main()
