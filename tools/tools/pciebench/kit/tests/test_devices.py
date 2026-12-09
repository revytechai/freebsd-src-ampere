import io
import json
import os
import tempfile
import unittest

import kitpath

compare = kitpath.load("compare")
schema_check = kitpath.load("schema_check")
devcompare = kitpath.load("devcompare")
fx = kitpath.load("fixtures")

GPU = (13, 1, 0, 0, 0x10de, 0x2d04)
NIC = (2, 2, 0, 0, 0x14e4, 0x1752)
NVME = (4, 4, 0, 0, 0x15b7, 0x5045)
NEW = (12, 3, 0, 0, 0x1002, 0x7480)
UNREAD_BASE = (12, 1, 0, 0, 0x1002, 0x0000)
UNREAD_SERIES = (12, 1, 0, 0, 0x1002, 0x1478)
GPU_ID = "bar.pci13:1:0:0.reg20.wc.stream_bw"
NIC_ID = "cfg.pci2:2:0:0.read.w4"
NVME_ID = "cfg.pci4:4:0:0.read.w4"
NEW_ID = "cfg.pci12:3:0:0.read.w4"
HOST_ID = "ram.copy"


def run(argv):
    out = io.StringIO()
    rc = compare.main(argv, out)
    return rc, out.getvalue()


class DeviceCompareTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name

    def tearDown(self):
        self.tmp.cleanup()

    def boots(self, prefix, devices, per_boot):
        """per_boot: one list of (id, median, spread) for each boot."""
        paths = []
        for i, entries in enumerate(per_boot):
            p = os.path.join(self.root, "%s-%d" % (prefix, i + 1))
            ms = [fx.measure(mid, med, spread,
                             role="control" if mid == HOST_ID else "probe")
                  for mid, med, spread in entries]
            fx.write_boot(p, "%s-%d" % (prefix, i + 1), devices, ms)
            paths.append(p)
        return paths

    def compare(self, base, series, *flags):
        return run(list(flags) + base + ["--"] + series)

    def test_a_device_that_is_the_same_passes(self):
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 2)]] * 3)
        series = self.boots("B", [GPU], [[(GPU_ID, 101, 2)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)
        self.assertEqual(text.splitlines()[0],
                         "PASS: no device that worked before is slower")

    def test_a_slower_device_fails_and_is_named_first(self):
        base = self.boots("A", [GPU, NIC], [[(GPU_ID, 100, 2),
                                             (NIC_ID, 50, 1)]] * 3)
        series = self.boots("B", [GPU, NIC], [[(GPU_ID, 40, 2),
                                               (NIC_ID, 50, 1)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 1)
        first = text.splitlines()[0]
        self.assertTrue(first.startswith("FAIL: "))
        self.assertIn("pci13:1:0:0", first)
        self.assertIn(GPU_ID, first)
        self.assertNotIn("pci2:2:0:0", first)
        self.assertIn("-60.0%", first)

    def test_a_faster_device_passes(self):
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 2)]] * 3)
        series = self.boots("B", [GPU], [[(GPU_ID, 150, 2)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)
        self.assertIn("faster", text)

    def test_noise_across_boots_is_not_slower(self):
        # The medians of the boots differ by 40, so a drop of 15 is no signal.
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 1)], [(GPU_ID, 140, 1)],
                                       [(GPU_ID, 120, 1)]])
        series = self.boots("B", [GPU], [[(GPU_ID, 105, 1)], [(GPU_ID, 90, 1)],
                                         [(GPU_ID, 110, 1)]])
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)

    def test_noise_within_a_boot_is_not_slower(self):
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 60)]] * 3)
        series = self.boots("B", [GPU], [[(GPU_ID, 70, 2)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)

    def test_a_device_only_under_the_series_is_listed_not_judged(self):
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 2)]] * 3)
        series = self.boots("B", [GPU, NEW], [[(GPU_ID, 100, 2),
                                               (NEW_ID, 9, 1)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)
        line = [l for l in text.splitlines() if "pci12:3:0:0" in l][0]
        self.assertIn("only under the series", line)

    def test_a_device_with_another_identity_is_not_judged(self):
        base = self.boots("A", [UNREAD_BASE], [[("cfg.pci12:1:0:0.read.w4",
                                                 100, 1)]] * 3)
        series = self.boots("B", [UNREAD_SERIES], [[("cfg.pci12:1:0:0.read.w4",
                                                     10, 1)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 2)

    def test_identity_change_beside_a_working_device_is_listed(self):
        base = self.boots("A", [GPU, UNREAD_BASE],
                          [[(GPU_ID, 100, 2), ("cfg.pci12:1:0:0.read.w4", 5, 1)]] * 3)
        series = self.boots("B", [GPU, UNREAD_SERIES],
                            [[(GPU_ID, 100, 2), ("cfg.pci12:1:0:0.read.w4", 1, 1)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)
        line = [l for l in text.splitlines() if "pci12:1:0:0" in l][0]
        self.assertIn("identity changed", line)

    def test_a_measure_that_stopped_working_fails(self):
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 2)]] * 3)
        series = self.boots("B", [GPU], [[]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 1)
        first = text.splitlines()[0]
        self.assertTrue(first.startswith("FAIL: "))
        self.assertIn(GPU_ID + " lost", first)

    def test_a_measure_missing_from_one_series_boot_fails(self):
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 2)]] * 3)
        series = self.boots("B", [GPU], [[(GPU_ID, 100, 2)], [], [(GPU_ID, 100, 2)]])
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 1)

    def test_a_measure_missing_from_one_base_boot_is_still_judged(self):
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 2)], [], [(GPU_ID, 100, 2)]])
        series = self.boots("B", [GPU], [[(GPU_ID, 100, 2)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)

    def test_a_device_that_vanished_fails(self):
        base = self.boots("A", [GPU, NVME], [[(GPU_ID, 100, 2),
                                              (NVME_ID, 5, 1)]] * 3)
        series = self.boots("B", [GPU], [[(GPU_ID, 100, 2)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 1)
        self.assertIn("pci4:4:0:0", text.splitlines()[0])
        self.assertIn("lost", text.splitlines()[0])

    def test_a_device_that_stopped_answering_fails(self):
        gone = (13, 1, 0, 0, 0xffff, 0xffff)
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 2)]] * 3)
        series = self.boots("B", [gone], [[(GPU_ID, 100, 2)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 1)
        self.assertIn("pci13:1:0:0", text.splitlines()[0])

    def test_a_neutral_measure_that_changed_is_not_a_failure(self):
        for name, n in (("A", 0), ("B", 20000)):
            p = os.path.join(self.root, name)
            fx.write_boot(p, name, [GPU], [fx.measure(GPU_ID, 100, 1)])
            kmod = fx.kmod_doc({("13:1:0:0", 20, "unaligned"): [
                {"wc_unaligned_fixups": str(n)}]})
            with open(os.path.join(p, "kmod.json"), "w") as f:
                json.dump(kmod, f)
        rc, text = run([os.path.join(self.root, "A"), "--",
                        os.path.join(self.root, "B")])
        self.assertEqual(rc, 0)
        self.assertIn("changed", text)

    def test_devperf_measures_are_compared_per_device(self):
        def doc(rate):
            return {"devices": [{"selector": {"domain": 4, "bus": 4, "slot": 0,
                                              "function": 0},
                                 "measures": [{"id": "nvme.dd.read",
                                               "available": True,
                                               "median": rate, "spread": 2,
                                               "unit": "MiB/s",
                                               "direction": "higher_is_better",
                                               "role": "probe"}]}]}
        for name, rate in (("A", 3000), ("B", 1500)):
            p = os.path.join(self.root, name)
            fx.write_boot(p, name, [NVME], [], devperf=doc(rate))
        rc, text = run([os.path.join(self.root, "A"), "--",
                        os.path.join(self.root, "B")])
        self.assertEqual(rc, 1)
        self.assertIn("pci4:4:0:0", text.splitlines()[0])
        self.assertIn("devperf.pci4:4:0:0.nvme.dd.read", text.splitlines()[0])

    def test_the_device_list_falls_back_to_the_result(self):
        p = os.path.join(self.root, "A")
        fx.write_boot(p, "A", [GPU], [fx.measure(GPU_ID, 100, 1)])
        os.remove(os.path.join(p, "devices.json"))
        with open(os.path.join(p, "pciebench.json")) as f:
            result = json.load(f)
        result["devices"] = [{"selector": {"domain": 13, "bus": 1, "slot": 0,
                                           "function": 0},
                              "vendor": 0x10de, "device": 0x2d04}]
        with open(os.path.join(p, "pciebench.json"), "w") as f:
            json.dump(result, f)
        ids, _ = devcompare.load_boot(p)
        self.assertEqual(ids, {"13:1:0:0": "10de:2d04"})

    def test_a_device_only_under_the_base_is_listed(self):
        base = self.boots("A", [GPU, NVME], [[(GPU_ID, 100, 2),
                                              (NVME_ID, 5, 1)]] * 3)
        series = self.boots("B", [GPU], [[(GPU_ID, 100, 2)]] * 3)
        rc, text = self.compare(base, series)
        line = [l for l in text.splitlines() if "pci4:4:0:0" in l][1]
        self.assertIn("only under the base", line)

    def test_a_control_that_moved_is_a_warning_not_a_verdict(self):
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 2), (HOST_ID, 1000, 5)]] * 3)
        series = self.boots("B", [GPU], [[(GPU_ID, 100, 2), (HOST_ID, 500, 5)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)
        self.assertIn("WARNING: a control moved", text)

    def test_a_value_that_is_not_a_number_is_not_a_measure(self):
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 2), (NIC_ID, 5, 1)]])
        series = self.boots("B", [GPU], [[(GPU_ID, 100, 2)]])
        for path in (os.path.join(self.root, "A-1", "pciebench.json"),):
            with open(path) as f:
                doc = json.load(f)
            doc["measures"][1]["median"] = None
            with open(path, "w") as f:
                json.dump(doc, f)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)

    def test_a_flag_after_the_separator_is_refused(self):
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 2)]])
        series = self.boots("B", [GPU], [[(GPU_ID, 100, 2)]])
        self.assertEqual(run(base + ["--"] + series + ["--json"])[0], 2)

    def test_the_keys_that_describe_a_run_are_not_measures(self):
        kmod = fx.kmod_doc({("13:1:0:0", 20, "aligned"): [
            {"wc_stream_kibps": "100", "runs": str(i), "rule": "0"}
            for i in (1, 5, 9)]})
        for name, runs in (("A", 1), ("B", 20)):
            p = os.path.join(self.root, name)
            fx.write_boot(p, name, [GPU], [fx.measure(GPU_ID, 1, 0)])
            with open(os.path.join(p, "kmod.json"), "w") as f:
                json.dump(kmod, f)
        rc, text = run([os.path.join(self.root, "A"), "--",
                        os.path.join(self.root, "B")])
        self.assertNotIn(".runs", text)
        self.assertNotIn(".rule", text)
        self.assertIn("wc_stream_kibps", text)

    def test_json_has_the_verdict_per_device(self):
        base = self.boots("A", [GPU, NIC], [[(GPU_ID, 100, 2),
                                             (NIC_ID, 50, 1)]] * 3)
        series = self.boots("B", [GPU, NIC], [[(GPU_ID, 40, 2),
                                               (NIC_ID, 50, 1)]] * 3)
        rc, text = self.compare(base, series, "--json")
        doc = json.loads(text)
        self.assertEqual(rc, 1)
        self.assertEqual(doc["status"], "fail")
        by = {d["selector"]: d for d in doc["devices"]}
        self.assertEqual(by["pci13:1:0:0"]["verdict"], "slower")
        self.assertEqual(by["pci2:2:0:0"]["verdict"], "same")
        self.assertEqual(doc["schema"]["name"], "pciebench.compare.devices")
        self.assertEqual(doc["boots"], {"base": 3, "series": 3})

    def test_the_json_validates_against_its_schema_and_not_when_broken(self):
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 2), (HOST_ID, 9, 1)]] * 3)
        series = self.boots("B", [GPU, NEW], [[(GPU_ID, 40, 2), (NEW_ID, 3, 1),
                                               (HOST_ID, 9, 1)]] * 3)
        rc, text = self.compare(base, series, "--json")
        schema_path = os.path.join(kitpath.SCHEMA_DIR,
                                   "pciebench.compare.devices.schema.json")
        with open(schema_path) as f:
            schema = json.load(f)
        doc = json.loads(text)
        self.assertEqual(schema_check.errors(schema, doc, schema, "$"), [])
        doc["status"] = "maybe"
        self.assertNotEqual(schema_check.errors(schema, doc, schema, "$"), [])

    def test_nothing_to_compare_is_an_error(self):
        base = self.boots("A", [GPU], [[]])
        series = self.boots("B", [GPU], [[]])
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 2)

    def test_two_disjoint_device_sets_fail_because_the_base_ones_are_gone(self):
        base = self.boots("A", [GPU], [[(GPU_ID, 100, 2)]])
        series = self.boots("B", [NIC], [[(NIC_ID, 100, 2)]])
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 1)


if __name__ == "__main__":
    unittest.main()
