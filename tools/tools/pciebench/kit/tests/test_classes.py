"""The comparison of two kernels: what the fix changes, and what it must not."""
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
NEW = (12, 3, 0, 0, 0x1002, 0x7480)
# The first pass over a window through a mapping that can write is a cost of the
# fix; through one that cannot it is not (WC_FIRST).
FIRST = "bar.pci13:1:0:0.reg20.rw.stream_bw_first"
WC_FIRST = "bar.pci13:1:0:0.reg20.wc.stream_bw_first"
UC_FIRST = "bar.pci13:1:0:0.reg20.uc.stream_bw_first"
SECOND = "bar.pci13:1:0:0.reg20.wc.stream_bw_second"
WRITE8 = "bar.pci13:1:0:0.reg20.wc.write_bw_8"
WRITE16 = "bar.pci13:1:0:0.reg20.uc.write_bw_16"
MISMATCHES = "bar.pci13:1:0:0.reg20.wc.write_readback_mismatches"
LATENCY = "bar.pci13:1:0:0.reg20.wc.random_latency"
NIC_ID = "cfg.pci2:2:0:0.read.w4"
NEW_ID = "cfg.pci12:3:0:0.read.w4"
TOTAL_ID = "cfg.read.w4"
KMOD_FIRST = "kmod.13:1:0:0.reg20.wc_stream_first_kibps"
KMOD_UNALIGNED = "kmod.13:1:0:0.reg20.wc_unaligned_ps"
CONSOLE = "devperf.console.scroll_lines_per_s"
NVME = (4, 4, 0, 0, 0x15b7, 0x5045)
FRAME_BUFFER = (0xffff0000c0000000, 0xffff0000c0100000)
OTHER_RANGE = (0xffff0000d0000000, 0xffff0000d0010000)
RAM_RANGE = (0xffff000000000000, 0xffff000080000000)
UNMATCHED_RANGE = (0xffff0000e0000000, 0xffff0000e0001000)


def run(argv):
    out = io.StringIO()
    rc = compare.main(argv, out)
    return rc, out.getvalue()


class ClassTest(unittest.TestCase):
    def test_which_measures_the_fix_changes(self):
        changed = (FIRST, WRITE8, WRITE16, KMOD_UNALIGNED, CONSOLE,
                   "bar.pci13:1:0:0.reg20.rw.stream_bw_second",
                   "bar.pci13:1:0:0.reg20.rw.random_latency",
                   "bar.pci13:1:0:0.reg20.rw.libc_memset_kibps",
                   "kmod.13:1:0:0.reg20.wc_stream_first_ldp16_kibps",
                   "kmod.13:1:0:0.reg20.wc_stream_second_ldp16_kibps",
                   "kmod.13:1:0:0.reg20.copy_toio_matched_kibps",
                   "kmod.13:1:0:0.reg20.copy_fromio_mismatched_kibps",
                   "kmod.13:1:0:0.reg20.copy_memset_mismatched_kibps",
                   "kmod.13:1:0:0.reg20.copy_fixups_mismatched",
                   "kmod.13:1:0:0.reg20.wc_write16_kibps",
                   "kmod.13:1:0:0.reg20.wc_unaligned_fixups")
        unchanged = (SECOND, LATENCY, MISMATCHES, NIC_ID, TOTAL_ID, "ram.copy",
                     WC_FIRST, UC_FIRST, KMOD_FIRST,
                     "kmod.13:1:0:0.reg20.uc_stream_first_kibps",
                     "bar.pci13:1:0:0.reg20.dev.alias_readback_matches",
                     "exec.loop", "kmod.13:1:0:0.reg20.wc_stream_second_kibps",
                     "kmod.13:1:0:0.reg20.wc_memcpy_kibps",
                     "kmod.13:1:0:0.reg20.wc_map_ps",
                     "bar.pci13:1:0:0.reg20.wc.stream_bw",
                     "devperf.pci4:4:0:0.nvme.nda0.sequential_read")
        for mid in changed:
            self.assertEqual(devcompare.measure_class(mid),
                             devcompare.MEASURE_CLASS_CHANGED_BY_FIX, mid)
        for mid in unchanged:
            self.assertEqual(devcompare.measure_class(mid),
                             devcompare.MEASURE_CLASS_UNCHANGED_BY_FIX, mid)

    def test_the_words_of_the_classes(self):
        self.assertEqual(devcompare.MEASURE_CLASS_UNCHANGED_BY_FIX,
                         "unchanged_by_fix")
        self.assertEqual(devcompare.MEASURE_CLASS_CHANGED_BY_FIX,
                         "changed_by_fix")


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name

    def tearDown(self):
        self.tmp.cleanup()

    def boots(self, prefix, devices, per_boot, **extra):
        """per_boot: a list of (id, median, spread) lists, one for each boot."""
        paths = []
        for i, entries in enumerate(per_boot):
            path = os.path.join(self.root, "%s-%d" % (prefix, i + 1))
            ms = [fx.measure(mid, med, spread,
                             direction="lower_is_better" if
                             mid.endswith("_ps") else "higher_is_better",
                             role="control" if mid.startswith("ram.") else
                             "probe") for mid, med, spread in entries]
            kw = {k: (v[i] if isinstance(v, list) else v)
                  for k, v in extra.items()}
            fx.write_boot(path, "%s-%d" % (prefix, i + 1), devices, ms, **kw)
            paths.append(path)
        return paths

    def compare(self, base, series, *flags):
        return run(list(flags) + base + ["--"] + series)


def kmod_doc(runs):
    """One probe's runs, each a dict of the values of one run of the module."""
    return {"schema": {"name": "pciebench.kmod-result",
                       "version": fx.version("1.0.0")},
            "probes": [{"device": "13:1:0:0", "bar": 20, "runs": [
                {"run": i, "phase": "aligned", "status": "ok", "values": v}
                for i, v in enumerate(runs)]}]}


class ReadViewTest(Base):
    """A mapping that cannot write reads as fast as before; what needs a mapping
    that can write is a cost, and a kernel with a copy of its own makes no
    unaligned access in it."""
    def test_the_first_pass_of_a_mapping_that_cannot_write_is_judged(self):
        base = self.boots("A", [GPU], [[(WC_FIRST, 21, 1), (UC_FIRST, 21, 1)]] * 3)
        series = self.boots("B", [GPU], [[(WC_FIRST, 14, 1),
                                          (UC_FIRST, 21, 1)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 1)
        self.assertIn(WC_FIRST + " slower", text.splitlines()[0])
        self.assertNotIn(UC_FIRST + " slower", text.splitlines()[0])

    def test_the_read_write_first_pass_is_still_a_cost(self):
        base = self.boots("A", [GPU], [[(WC_FIRST, 21, 1), (FIRST, 21, 1)]] * 3)
        series = self.boots("B", [GPU], [[(WC_FIRST, 21, 1),
                                          (FIRST, 14, 1)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0, text.splitlines()[0])
        self.assertIn(FIRST, text.split("Cost of the Device mappings")[1])

    def copy_boots(self, prefix, matched, mismatched, framework=None,
                   fixups=0):
        runs = []
        for _ in range(3):
            v = {"copy_toio_matched_kibps": str(matched),
                 "copy_toio_mismatched_kibps": str(mismatched),
                 "copy_fixups_mismatched": str(fixups)}
            if framework is not None:
                v["copy_framework"] = framework
            runs.append(dict(v))
        return self.boots(prefix, [GPU], [[(SECOND, 73, 2)]] * 3,
                          kmod=[kmod_doc(runs)] * 3)

    def test_the_copies_are_costs_with_the_factor_of_their_alignment(self):
        base = self.copy_boots("A", 140000, 10000)
        series = self.copy_boots("B", 140000, 70000)
        rc, js = self.compare(base, series, "--json")
        doc = json.loads(js)
        row = [c for c in doc["costs"] if c["id"].endswith(
            "copy_toio_mismatched_kibps")][0]
        self.assertEqual(row["class"], "changed_by_fix")
        self.assertAlmostEqual(row["matched_over_mismatched"]["base"], 14.0)
        self.assertAlmostEqual(row["matched_over_mismatched"]["series"], 2.0)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0, text.splitlines()[0])
        self.assertIn("matched/mismatched: base x14.00, series x2.00", text)

    def test_a_kernel_with_its_own_copy_must_make_no_unaligned_access(self):
        base = self.copy_boots("A", 140000, 10000, "no", 64)
        series = self.copy_boots("B", 140000, 140000, "yes", 4)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 1)
        self.assertIn("copy_fixups_mismatched is 4", text.splitlines()[0])
        rc, js = self.compare(base, series, "--json")
        self.assertEqual(json.loads(js)["status"], "fail")
        self.assertEqual(json.loads(js)["copy_fixups"][0]["median"], 4)

    def test_without_its_own_copy_the_fixups_are_a_cost_only(self):
        base = self.copy_boots("A", 140000, 10000, "no", 64)
        series = self.copy_boots("B", 140000, 10000, "no", 64)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0, text.splitlines()[0])
        series = self.copy_boots("C", 140000, 140000, "yes", 0)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0, text.splitlines()[0])

    def test_matched_factors_skips_a_side_that_is_absent(self):
        # A base boot whose module predates the copies (2.5.0) has no copy
        # rows; the pair must be skipped, not raise TypeError.
        rows = [
            {"id": "kmod.13:1:0:0.reg20.copy_toio_mismatched_kibps",
             "base": {"median": 10000, "spread": 1},
             "series": {"median": 70000, "spread": 1}},
            {"id": "kmod.13:1:0:0.reg20.copy_toio_matched_kibps",
             "base": None,
             "series": {"median": 140000, "spread": 1}},
        ]
        self.assertEqual(devcompare.matched_factors(rows), {})
        rows[1]["base"] = {"median": 140000, "spread": 1}
        rows[1]["series"] = None
        self.assertEqual(devcompare.matched_factors(rows), {})

    def test_the_sixteen_byte_first_pass_has_its_own_cold_window(self):
        e = devcompare.kmod_entries(kmod_doc([
            {"wc_stream_first_ldp16_kibps": "26000",
             "ldp16_windows_fresh": "1"},
            {"wc_stream_first_ldp16_kibps": "70000",
             "ldp16_windows_fresh": "0"},
            {"wc_stream_first_ldp16_kibps": "26500",
             "ldp16_windows_fresh": "1"}]))
        m = e["kmod.13:1:0:0.reg20.wc_stream_first_ldp16_kibps"]
        self.assertEqual((m["median"], m["spread"]), (26250, 500))
        self.assertEqual(m["unit"], "KiB/s")

    def test_the_counts_of_the_copies_have_a_unit_and_no_direction(self):
        e = devcompare.kmod_entries(kmod_doc([
            {"copy_fixups_matched": "0", "copy_fixups_mismatched": "64"}]))
        m = e["kmod.13:1:0:0.reg20.copy_fixups_mismatched"]
        self.assertEqual(m["unit"], "count")
        self.assertEqual(m["direction"], "neutral")


class CostTest(Base):
    def test_a_slower_first_pass_is_a_cost_and_not_a_failure(self):
        base = self.boots("A", [GPU], [[(FIRST, 21, 1), (SECOND, 73, 2)]] * 3)
        series = self.boots("B", [GPU], [[(FIRST, 14, 1), (SECOND, 73, 2)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)
        self.assertEqual(text.splitlines()[0],
                         "PASS: no device that worked before is slower")
        self.assertIn("Cost of the Device mappings", text)
        line = [l for l in text.splitlines() if FIRST in l][-1]
        self.assertIn("x1.5", line)
        self.assertNotIn(SECOND, text.split("Cost of the Device mappings")[1])

    def test_a_slower_second_pass_is_still_a_failure(self):
        base = self.boots("A", [GPU], [[(FIRST, 21, 1), (SECOND, 73, 2)]] * 3)
        series = self.boots("B", [GPU], [[(FIRST, 21, 1), (SECOND, 40, 2)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 1)
        self.assertIn(SECOND, text.splitlines()[0])

    def test_the_cost_table_is_printed_even_when_nothing_is_in_it(self):
        base = self.boots("A", [GPU], [[(SECOND, 73, 2)]] * 3)
        series = self.boots("B", [GPU], [[(SECOND, 73, 2)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)
        self.assertIn("Cost of the Device mappings", text)

    def test_the_cost_factor_is_how_many_times_slower(self):
        # a rate that halves and a time that doubles are both x2.0
        base = self.boots("A", [GPU], [[(WRITE8, 400, 4), (KMOD_UNALIGNED, 100,
                                                          1)]] * 3)
        series = self.boots("B", [GPU], [[(WRITE8, 200, 4), (KMOD_UNALIGNED,
                                                            200, 1)]] * 3)
        rc, text = self.compare(base, series, "--json")
        doc = json.loads(text)
        factors = {c["id"]: c["factor"] for c in doc["costs"]}
        self.assertEqual(factors[WRITE8], 2.0)
        self.assertEqual(factors[KMOD_UNALIGNED], 2.0)
        for c in doc["costs"]:
            self.assertEqual(c["class"], "changed_by_fix")
            self.assertIn("spread_base", c)
            self.assertIn("spread_series", c)

    def test_a_cost_inside_the_spread_has_a_factor_and_no_verdict(self):
        base = self.boots("A", [GPU], [[(FIRST, 21, 30)]] * 3)
        series = self.boots("B", [GPU], [[(FIRST, 14, 30)]] * 3)
        rc, text = self.compare(base, series, "--json")
        doc = json.loads(text)
        self.assertEqual(doc["costs"][0]["verdict"], "same")
        self.assertAlmostEqual(doc["costs"][0]["factor"], 1.5)

    def test_every_row_of_the_json_has_its_class(self):
        base = self.boots("A", [GPU], [[(FIRST, 21, 1), (LATENCY, 1200, 5)]] * 3)
        series = self.boots("B", [GPU], [[(FIRST, 14, 1), (LATENCY, 1100,
                                                          5)]] * 3)
        rc, text = self.compare(base, series, "--json")
        doc = json.loads(text)
        classes = {m["id"]: m["class"] for d in doc["devices"]
                   for m in d["measures"]}
        self.assertEqual(classes[FIRST], "changed_by_fix")
        self.assertEqual(classes[LATENCY], "unchanged_by_fix")
        self.assertEqual(doc["mode"], "fix")

    def test_the_console_is_a_cost(self):
        def devperf(rate):
            return {"devices": [], "console": {"workloads": [], "measures": [{
                "id": "console.scroll_lines_per_s", "available": True,
                "median": rate, "spread": 10, "unit": "lines/s",
                "direction": "higher_is_better", "role": "probe"}]}}
        base = self.boots("A", [GPU], [[(LATENCY, 1200, 5)]] * 3,
                          devperf=[devperf(9000)] * 3)
        series = self.boots("B", [GPU], [[(LATENCY, 1200, 5)]] * 3,
                            devperf=[devperf(1800)] * 3)
        rc, text = self.compare(base, series, "--json")
        self.assertEqual(rc, 0)
        factors = {c["id"]: c["factor"] for c in json.loads(text)["costs"]}
        self.assertEqual(factors[CONSOLE], 5.0)

    def test_the_json_with_costs_validates_against_its_schema(self):
        base = self.boots("A", [GPU], [[(FIRST, 21, 1), (SECOND, 73, 2)]] * 3,
                          maps=fx.kernel_maps(RAM_RANGE + ("WB",)))
        series = self.boots("B", [GPU], [[(FIRST, 14, 1), (SECOND, 73, 2)]] * 3,
                            maps=fx.kernel_maps(RAM_RANGE + ("WB",)))
        rc, text = self.compare(base, series, "--json")
        with open(os.path.join(kitpath.SCHEMA_DIR,
                               "pciebench.compare.devices.schema.json")) as f:
            schema = json.load(f)
        doc = json.loads(text)
        self.assertEqual(schema_check.errors(schema, doc, schema, "$"), [])
        doc["mode"] = "sideways"
        self.assertNotEqual(schema_check.errors(schema, doc, schema, "$"), [])


class KeptTest(Base):
    """B with the BAR kept is A's attributes on the series' kernel."""
    def kmod(self, first, kept_first):
        def rec(i, keep, value):
            return {"run": i, "phase": "aligned", "keep": keep,
                    "status": "ok",
                    "values": {"wc_stream_first_kibps": str(value)}}
        runs = ([rec(i, "off", first) for i in range(3)] +
                [rec(i, "on", kept_first) for i in range(3)])
        return {"schema": {"name": "pciebench.kmod-result",
                           "version": fx.version("1.0.0")},
                "probes": [{"device": "13:1:0:0", "bar": 20, "runs": runs}]}

    def test_the_kept_values_are_judged_against_the_base_on_every_class(self):
        base = self.boots("A", [GPU], [[(FIRST, 21, 1), (SECOND, 73, 2)]] * 3,
                          kmod=[self.kmod(21000, 21000)] * 3)
        series = self.boots("B", [GPU], [[(FIRST, 14, 1), (SECOND, 73, 2)]] * 3,
                            kept=[[fx.measure(FIRST, 21, 1),
                                   fx.measure(SECOND, 73, 2)]] * 3,
                            kmod=[self.kmod(14000, 21000)] * 3)
        rc, text = self.compare(base, series, "--kept")
        self.assertEqual(rc, 0, text)
        self.assertEqual(text.splitlines()[0],
                         "PASS: no device that worked before is slower")
        rc, js = self.compare(base, series, "--kept", "--json")
        doc = json.loads(js)
        self.assertEqual(doc["mode"], "kept")
        ids = {m["id"]: m for d in doc["devices"] for m in d["measures"]}
        self.assertEqual(ids[FIRST]["series"]["median"], 21)
        self.assertEqual(ids[KMOD_FIRST]["series"]["median"], 21000)

    def test_a_kept_first_pass_that_is_slower_fails_the_kept_comparison(self):
        base = self.boots("A", [GPU], [[(FIRST, 21, 1)]] * 3)
        series = self.boots("B", [GPU], [[(FIRST, 14, 1)]] * 3,
                            kept=[[fx.measure(FIRST, 14, 1)]] * 3)
        rc, text = self.compare(base, series, "--kept")
        self.assertEqual(rc, 1)
        self.assertIn(FIRST, text.splitlines()[0])
        # the same boots without --kept: a cost, not a failure
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)

    def test_a_series_boot_without_the_kept_run_is_said(self):
        base = self.boots("A", [GPU], [[(FIRST, 21, 1)]] * 3)
        series = self.boots("B", [GPU], [[(FIRST, 14, 1)]] * 3)
        rc, text = self.compare(base, series, "--kept")
        self.assertEqual(rc, 1)
        self.assertIn("kept", text.splitlines()[0])


class DiskNamesTest(Base):
    """Results of older runs name the disk measures by the disk's name, which
    the kernel numbers by the order it finds the controllers in."""
    def devperf(self, disk):
        return {"devices": [{
            "selector": {"domain": 4, "bus": 4, "slot": 0, "function": 0},
            "facts": {"namespaces": [disk]},
            "measures": [{"id": "nvme.%s.sequential_read" % disk,
                          "available": True, "median": 3000, "spread": 20,
                          "unit": "MiB/s", "direction": "higher_is_better",
                          "role": "probe"}]}]}

    def test_a_disk_that_changed_its_name_is_the_same_disk(self):
        base = self.boots("A", [GPU, NVME], [[(SECOND, 73, 2)]] * 3,
                          devperf=[self.devperf("nda0")] * 3)
        series = self.boots("B", [GPU, NVME], [[(SECOND, 73, 2)]] * 3,
                            devperf=[self.devperf("nda1")] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0, text.splitlines()[0])
        self.assertIn("devperf.pci4:4:0:0.nvme.ns1.sequential_read", text)
        self.assertNotIn("nda", text.split("Per measure")[1])

    def test_a_result_with_the_namespace_id_uses_it(self):
        d = self.devperf("nda1")
        d["devices"][0]["facts"]["namespace_ids"] = {"nda1": 2}
        for m in d["devices"][0]["measures"]:
            m["id"] = "nvme.ns2.sequential_read"
        entries = devcompare.devperf_entries(d)
        self.assertIn("devperf.pci4:4:0:0.nvme.ns2.sequential_read", entries)


class WindowsTest(Base):
    """A first pass over a window that may have been read before is no cold
    first pass, and is left out; each mapping says for itself."""
    def kmod(self, rows):
        """rows: (wc first, wc fresh, uc first, uc fresh) for each run."""
        runs = [{"run": i, "phase": "aligned", "status": "ok", "values": {
            "wc_stream_first_kibps": str(wc), "wc_windows_fresh": str(wf),
            "uc_stream_first_kibps": str(uc), "uc_windows_fresh": str(uf)}}
            for i, (wc, wf, uc, uf) in enumerate(rows)]
        return {"schema": {"name": "pciebench.kmod-result",
                           "version": fx.version("1.0.0")},
                "probes": [{"device": "13:1:0:0", "bar": 20, "runs": runs}]}

    def entries(self, rows):
        return devcompare.kmod_entries(self.kmod(rows))

    def test_a_stale_window_leaves_its_own_first_pass_out_and_no_other(self):
        e = self.entries([(21000, 1, 22000, 1), (70000, 0, 23000, 1),
                          (22000, 1, 71000, 0)])
        wc = e["kmod.13:1:0:0.reg20.wc_stream_first_kibps"]
        uc = e["kmod.13:1:0:0.reg20.uc_stream_first_kibps"]
        self.assertEqual((wc["median"], wc["spread"]), (21500, 1000))
        self.assertEqual((uc["median"], uc["spread"]), (22500, 1000))

    def test_a_mapping_whose_windows_were_all_stale_has_no_first_pass(self):
        e = self.entries([(70000, 0, 22000, 1), (71000, 0, 23000, 1)])
        self.assertNotIn("kmod.13:1:0:0.reg20.wc_stream_first_kibps", e)
        self.assertIn("kmod.13:1:0:0.reg20.uc_stream_first_kibps", e)

    def test_an_older_result_without_the_words_is_taken_as_cold(self):
        runs = [{"run": 0, "phase": "aligned", "status": "ok", "values": {
            "wc_stream_first_kibps": "21000"}}]
        doc = {"probes": [{"device": "13:1:0:0", "bar": 20, "runs": runs}]}
        self.assertIn("kmod.13:1:0:0.reg20.wc_stream_first_kibps",
                      devcompare.kmod_entries(doc))


class GrantedTest(Base):
    def kmod(self, wc, uc, keep):
        runs = [{"run": 0, "phase": "aligned", "status": "ok", "keep": k,
                 "values": {"wc_granted": wc[k], "uc_granted": uc[k],
                            "wc_map_ps": "5"}} for k in keep]
        return {"schema": {"name": "pciebench.kmod-result",
                           "version": fx.version("1.0.0")},
                "probes": [{"device": "13:1:0:0", "bar": 20, "runs": runs}]}

    def test_the_attributes_the_mappings_got_are_shown_for_each_kernel(self):
        wc = {"off": "device-nGnRE-bulk", "on": "write-through"}
        uc = {"off": "device-nGnRE", "on": "uncacheable"}
        base = self.boots("A", [GPU], [[(SECOND, 73, 2)]] * 3,
                          kmod=[self.kmod({"off": "write-through"},
                                          {"off": "uncacheable"}, ["off"])] * 3)
        series = self.boots("B", [GPU], [[(SECOND, 73, 2)]] * 3,
                            kmod=[self.kmod(wc, uc, ["off", "on"])] * 3)
        rc, text = self.compare(base, series)
        self.assertIn("Attributes the module's mappings got", text)
        self.assertIn("write-through", text)
        self.assertIn("device-nGnRE-bulk", text)
        rc, js = self.compare(base, series, "--json")
        doc = json.loads(js)
        got = {(g["side"], g["keep"]): (g["wc"], g["uc"])
               for g in doc["granted"]}
        self.assertEqual(got[("base", "off")], ("write-through",
                                                "uncacheable"))
        self.assertEqual(got[("series", "off")], ("device-nGnRE-bulk",
                                                  "device-nGnRE"))
        self.assertEqual(got[("series", "on")], ("write-through",
                                                 "uncacheable"))
        with open(os.path.join(kitpath.SCHEMA_DIR,
                               "pciebench.compare.devices.schema.json")) as f:
            schema = json.load(f)
        self.assertEqual(schema_check.errors(schema, doc, schema, "$"), [])


class LostTest(Base):
    def test_a_cost_measure_that_vanished_is_still_a_failure(self):
        base = self.boots("A", [GPU], [[(FIRST, 21, 1), (SECOND, 73, 2)]] * 3)
        series = self.boots("B", [GPU], [[(SECOND, 73, 2)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 1)
        self.assertIn(FIRST + " lost", text.splitlines()[0])


class MapsTest(Base):
    def maps(self, *ranges):
        return fx.kernel_maps(*ranges)

    def run_maps(self, base_maps, series_maps, *flags):
        base = self.boots("A", [GPU], [[(SECOND, 73, 2)]] * 3, maps=base_maps)
        series = self.boots("B", [GPU], [[(SECOND, 73, 2)]] * 3,
                            maps=series_maps)
        return self.compare(base, series, *flags)

    def test_the_frame_buffer_going_from_write_through_to_device_is_listed(self):
        rc, text = self.run_maps(
            self.maps(RAM_RANGE + ("WB",), FRAME_BUFFER + ("WT",)),
            self.maps(RAM_RANGE + ("WB",), FRAME_BUFFER + ("DEV-BULK",)))
        self.assertEqual(rc, 0, text)
        self.assertIn("WT -> DEV-BULK", text)
        self.assertIn("0xffff0000c0000000-0xffff0000c0100000", text)
        self.assertEqual(text.splitlines()[0],
                         "PASS: no device that worked before is slower")

    def x86(self, base, series, *flags):
        return self.run_maps(fx.kernel_maps_x86(*base),
                             fx.kernel_maps_x86(*series), *flags)

    def test_amd64_write_combining_becoming_uncacheable_is_allowed(self):
        rc, text = self.x86([FRAME_BUFFER + ("WC",), RAM_RANGE + ("WB",)],
                            [FRAME_BUFFER + ("UC",), RAM_RANGE + ("WB",)])
        self.assertEqual(rc, 0, text)
        self.assertIn("WC -> UC", text)

    def test_amd64_other_changes_fail(self):
        for old, new in (("WB", "UC"), ("WT", "UC"), ("WC", "WB"),
                         ("UC", "WC")):
            rc, text = self.x86([OTHER_RANGE + (old,)],
                                [OTHER_RANGE + (new,)])
            self.assertEqual(rc, 1, (old, new))
            self.assertIn("%s -> %s" % (old, new), text.splitlines()[0])

    def three(self, *per_boot):
        return [fx.kernel_maps(*r) for r in per_boot]

    def compare_boots(self, a, b, *flags):
        """Compare the base boots with maps a against the series with maps b."""
        base = self.boots("A", [GPU], [[(SECOND, 73, 2)]] * 3, maps=a)
        series = self.boots("B", [GPU], [[(SECOND, 73, 2)]] * 3, maps=b)
        return self.compare(base, series, *flags)

    def test_a_range_that_differs_between_boots_of_one_kernel_is_not_judged(self):
        """The same kernel gives a dynamic range another attribute from boot to
        boot (the address is reused): that is not a change of the series."""
        stable = RAM_RANGE + ("WB",)
        a = self.three([stable, OTHER_RANGE + ("WB",)],
                       [stable, OTHER_RANGE + ("DEV",)],
                       [stable, OTHER_RANGE + ("WB",)])
        b = self.three([stable, OTHER_RANGE + ("DEV",)],
                       [stable, OTHER_RANGE + ("WB",)],
                       [stable, OTHER_RANGE + ("DEV",)])
        rc, text = self.compare_boots(a, b)
        self.assertEqual(rc, 0, text.splitlines()[0])
        self.assertNotIn("NOT ALLOWED", text)
        self.assertIn("differs between boots", text)
        rc, js = self.compare_boots(a, b, "--json")
        self.assertEqual(json.loads(js)["kernel_maps"]["unstable_bytes"],
                         OTHER_RANGE[1] - OTHER_RANGE[0])

    def test_a_stable_change_is_found_beside_unstable_ranges(self):
        stable = RAM_RANGE + ("WB",)
        a = self.three([stable, FRAME_BUFFER + ("WT",), OTHER_RANGE + ("WB",)],
                       [stable, FRAME_BUFFER + ("WT",), OTHER_RANGE + ("DEV",)],
                       [stable, FRAME_BUFFER + ("WT",), OTHER_RANGE + ("WB",)])
        b = self.three([stable, FRAME_BUFFER + ("DEV-BULK",),
                        OTHER_RANGE + ("DEV",)],
                       [stable, FRAME_BUFFER + ("DEV-BULK",),
                        OTHER_RANGE + ("WB",)],
                       [stable, FRAME_BUFFER + ("DEV-BULK",),
                        OTHER_RANGE + ("DEV",)])
        rc, text = self.compare_boots(a, b)
        self.assertEqual(rc, 0, text.splitlines()[0])
        self.assertIn("WT -> DEV-BULK", text)
        self.assertNotIn("NOT ALLOWED", text)

    def test_a_stable_ram_range_that_became_device_still_fails(self):
        a = self.three(*[[RAM_RANGE + ("WB",)]] * 3)
        b = self.three(*[[RAM_RANGE + ("DEV",)]] * 3)
        rc, text = self.compare_boots(a, b)
        self.assertEqual(rc, 1)
        self.assertIn("WB -> DEV", text.splitlines()[0])

    def test_each_architecture_allows_only_its_own_changes(self):
        # arm64 maps (five counts) never turn write-combining into uncacheable
        rc, text = self.run_maps(self.maps(OTHER_RANGE + ("WC",)),
                                 self.maps(OTHER_RANGE + ("UC",)))
        self.assertEqual(rc, 1)
        # amd64 maps (three counts) never get a Device attribute
        rc, text = self.x86([OTHER_RANGE + ("UC",)],
                            [OTHER_RANGE + ("DEV",)])
        self.assertEqual(rc, 1)

    def test_uncacheable_going_to_device_is_allowed_too(self):
        rc, text = self.run_maps(self.maps(OTHER_RANGE + ("UC",)),
                                 self.maps(OTHER_RANGE + ("DEV",)))
        self.assertEqual(rc, 0)
        self.assertIn("UC -> DEV", text)

    def test_ram_that_became_device_fails(self):
        rc, text = self.run_maps(
            self.maps(RAM_RANGE + ("WB",), FRAME_BUFFER + ("WT",)),
            self.maps(RAM_RANGE + ("DEV",), FRAME_BUFFER + ("DEV-BULK",)))
        self.assertEqual(rc, 1)
        first = text.splitlines()[0]
        self.assertTrue(first.startswith("FAIL: "))
        self.assertIn("WB -> DEV", first)
        self.assertIn("0xffff000000000000", first)

    def test_a_device_range_that_became_cacheable_fails(self):
        rc, text = self.run_maps(self.maps(OTHER_RANGE + ("DEV",)),
                                 self.maps(OTHER_RANGE + ("WT",)))
        self.assertEqual(rc, 1)
        self.assertIn("DEV -> WT", text.splitlines()[0])

    def test_a_range_only_one_kernel_has_is_not_a_change(self):
        rc, text = self.run_maps(
            self.maps(RAM_RANGE + ("WB",)),
            self.maps(RAM_RANGE + ("WB",), UNMATCHED_RANGE + ("DEV",)))
        self.assertEqual(rc, 0)
        self.assertIn("not in both", text)

    def test_a_split_range_is_listed_by_the_part_that_changed(self):
        rc, text = self.run_maps(
            self.maps((0x1000, 0x5000, "WT")),
            self.maps((0x1000, 0x2000, "WT"), (0x2000, 0x4000, "DEV-BULK"),
                      (0x4000, 0x5000, "WT")))
        self.assertEqual(rc, 0)
        self.assertIn("0x0000000000002000-0x0000000000004000", text)

    def test_maps_that_cannot_be_read_are_not_compared(self):
        rc, text = self.run_maps(self.maps(RAM_RANGE + ("WB",)),
                                 "this is not a kernel map\n")
        self.assertEqual(rc, 0)
        self.assertIn("kernel maps: not compared", text)
        self.assertIn("no range could be read", text)

    def test_no_maps_on_one_side_is_said_and_not_a_failure(self):
        base = self.boots("A", [GPU], [[(SECOND, 73, 2)]] * 3)
        series = self.boots("B", [GPU], [[(SECOND, 73, 2)]] * 3,
                            maps=self.maps(RAM_RANGE + ("WB",)))
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)
        self.assertIn("kernel maps: not compared", text)

    def test_the_json_lists_the_changes(self):
        rc, text = self.run_maps(
            self.maps(FRAME_BUFFER + ("WT",)),
            self.maps(FRAME_BUFFER + ("DEV-BULK",)), "--json")
        doc = json.loads(text)
        self.assertEqual(doc["kernel_maps"]["state"], "compared")
        change = doc["kernel_maps"]["changes"][0]
        self.assertEqual((change["from"], change["to"], change["allowed"]),
                         ("WT", "DEV-BULK", True))
        self.assertEqual(change["start"], FRAME_BUFFER[0])
        self.assertEqual(change["end"], FRAME_BUFFER[1])


class TotalsTest(Base):
    def test_totals_of_different_device_sets_are_printed_and_not_judged(self):
        base = self.boots("A", [GPU, NIC], [[(NIC_ID, 50, 1),
                                             (TOTAL_ID, 1000, 5)]] * 3)
        series = self.boots("B", [GPU, NIC, NEW], [[(NIC_ID, 50, 1),
                                                   (NEW_ID, 40, 1),
                                                   (TOTAL_ID, 800, 5)]] * 3)
        rc, text = self.compare(base, series)
        self.assertEqual(rc, 0)
        line = [l for l in text.splitlines()
                if l.startswith("host") and TOTAL_ID in l][0]
        self.assertIn("device sets differ: not judged", line)
        rc, js = self.compare(base, series, "--json")
        doc = json.loads(js)
        total = [c for c in doc["controls"] if c["id"] == TOTAL_ID][0]
        self.assertEqual(total["verdict"], "not judged")

    def test_totals_of_the_same_device_sets_are_judged(self):
        base = self.boots("A", [GPU, NIC], [[(NIC_ID, 50, 1),
                                             (TOTAL_ID, 1000, 5)]] * 3)
        series = self.boots("B", [GPU, NIC], [[(NIC_ID, 50, 1),
                                               (TOTAL_ID, 800, 5)]] * 3)
        rc, js = self.compare(base, series, "--json")
        total = [c for c in json.loads(js)["controls"]
                 if c["id"] == TOTAL_ID][0]
        self.assertEqual(total["verdict"], "slower")


if __name__ == "__main__":
    unittest.main()
