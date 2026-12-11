import json
import os
import tempfile
import unittest

import kitpath


run_perf = kitpath.load("run_perf")

LIST_DOC = {"devices": [
    {"selector": {"domain": 0, "bus": 12, "slot": 3, "function": 0},
     "display": True,
     "bars": [{"reg": 16, "prefetchable": True, "enabled": True,
               "length": 1 << 28, "is64": True, "skipped": False},
              {"reg": 36, "prefetchable": False, "enabled": True,
               "length": 1 << 20, "is64": False}]},
    {"selector": {"domain": 0, "bus": 4, "slot": 0, "function": 0},
     "display": False, "bars": []},
    {"selector": {"domain": 0, "bus": 13, "slot": 1, "function": 0},
     "display": True,
     "bars": [{"reg": 20, "prefetchable": True, "enabled": False,
               "length": 1 << 28, "is64": True},
              {"reg": 28, "prefetchable": True, "enabled": True,
               "length": 1 << 25, "is64": True, "skipped": True}]}]}

RESULT_DOC = {"schema": {"name": "pciebench.result"}, "measures": []}
COMPAT_DOC = {"schema": {"name": "pciebench.compat"}, "counter": False,
              "bars": []}


KERNEL_MAPS = ("\nDirect map:\n0xffff000000000000-0xffff000080000000 rw-"
               "sX--- WB 0 0 0 0 0\n\nKernel map:\n0xffff0000c0000000-"
               "0xffff0000c0100000 rw-sX--- WT 0 0 0 0 256\n")
NODE_NEW = "hw.pci.device_mappings"
NODE_OLD = "machdep.pcie_device_mappings"
ACTIVE_SYSCTL = NODE_OLD + ".active"
KEEP_SYSCTL = "debug.pciebench.keep"
HOLD_SYSCTL = "debug.pciebench.hold"
SYSCTL_SET_ARGV = 2  # literal: the words of "sysctl name=value"


class Fake:
    """Stands for the commands of the host and records every one of them."""

    def __init__(self, refuse_run_for=None, series=True, node=NODE_OLD):
        self.node = node if series else None
        self.calls = []
        self.sysctl = {}
        self.refuse_run_for = refuse_run_for
        self.compat_rc = 0
        self.loaded = False
        self.series = series

    def __call__(self, cmd):
        self.calls.append(list(cmd))
        name = os.path.basename(cmd[0])
        if name == "pciebench":
            if "--list" in cmd:
                return 0, json.dumps(LIST_DOC)
            return 0, json.dumps(RESULT_DOC)
        if name == "barcompat":
            return self.compat_rc, json.dumps(COMPAT_DOC)
        if name == "python3" and "devperf.py" in cmd[1]:
            return 0, json.dumps({"mode": "run", "devices": []})
        if name == "kldload":
            self.loaded = True
            return 0, ""
        if name == "kldunload":
            self.loaded = False
            return 0, ""
        if name == "sysctl":
            return self.do_sysctl(cmd[1:])
        return 0, "fake %s\n" % name

    def do_sysctl(self, args):
        if args and args[0] == "-n":
            if args[1] in (NODE_NEW + ".active", NODE_OLD + ".active"):
                return ((0, "1\n") if self.node and
                        args[1].startswith(self.node) else
                        (1, "unknown oid"))
            if args[1] == "vm.pmap.kernel_maps":
                return 0, KERNEL_MAPS
            return 0, "1\n"
        if len(args) == 1 and "=" in args[0]:
            key, value = args[0].split("=", 1)
            if key == "debug.pciebench.run":
                if self.refuse_run_for == self.sysctl.get("debug.pciebench.device"):
                    return 1, "Invalid argument"
                return 0, ""
            self.sysctl[key] = value
            return 0, ""
        if args and args[0] == "debug.pciebench":
            lines = ["debug.pciebench.status: ok", "debug.pciebench.version: 1.0.0"]
            for k in ("wc_stream_kibps", "uc_stream_kibps", "wc_unaligned_ps",
                      "wc_unaligned_fixups", "wc_map_ps"):
                lines.append("debug.pciebench.%s: 77" % k)
            return 0, "\n".join(lines) + "\n"
        return 0, "fake sysctl\n"


class RunnerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.out = os.path.join(self.tmp.name, "results")

    def tearDown(self):
        self.tmp.cleanup()

    def run_it(self, fake, extra=()):
        argv = [self.out, "--pciebench", "/x/pciebench", "--kmod",
                "/x/pciebench_kmod.ko", "--runs", "2", "--kmod-runs", "2"]
        return run_perf.main(list(argv) + list(extra), execute=fake,
                             out=open(os.devnull, "w"))

    def test_writes_the_files_and_the_marker(self):
        fake = Fake()
        rc = self.run_it(fake)
        self.assertEqual(rc, 0)
        for name in ("meta.json", "devices.json", "pciebench.json",
                     "kmod.json", "summary.txt", "status.json", "done"):
            self.assertTrue(os.path.exists(os.path.join(self.out, name)), name)
        self.assertEqual(open(os.path.join(self.out, "done")).read().strip(), "ok")

    def test_the_devices_are_measured_before_the_probe_and_after_the_tool(self):
        fake = Fake()
        self.run_it(fake, ["--devperf", "/x/devperf.py", "--devperf-runs", "2"])
        doc = json.load(open(os.path.join(self.out, "devperf.json")))
        self.assertEqual(doc["mode"], "run")
        steps = [s["name"] for s in json.load(
            open(os.path.join(self.out, "status.json")))["steps"]]
        self.assertEqual(steps, ["meta", "devices", "pciebench", "compat",
                                 "devperf", "kmod", "summary"])
        cmd = [c for c in fake.calls if c[0] == "python3"][0]
        self.assertIn("--install-missing", cmd)
        self.assertEqual(cmd[cmd.index("--runs") + 1], "2")

    def test_the_tool_gets_enough_passes_to_time_each_device(self):
        fake = Fake()
        self.run_it(fake)
        cmd = [c for c in fake.calls if c[-1] == "--json" and
               "--list" not in c and c[0].endswith("pciebench")][0]
        self.assertEqual(cmd[cmd.index("--cfg-passes") + 1], "64")

    def test_the_inventory_is_handed_to_the_device_tool(self):
        fake = Fake()
        self.run_it(fake, ["--devperf", "/x/devperf.py", "--inventory", "/inv"])
        cmd = [c for c in fake.calls if c[0] == "python3"][0]
        self.assertEqual(cmd[cmd.index("--inventory") + 1], "/inv")

    def test_no_devperf_by_default_so_the_older_kits_still_run(self):
        self.run_it(Fake())
        self.assertFalse(os.path.exists(os.path.join(self.out, "devperf.json")))

    def test_only_display_prefetchable_enabled_bars_are_probed(self):
        fake = Fake()
        self.run_it(fake)
        kmod = json.load(open(os.path.join(self.out, "kmod.json")))
        got = sorted((p["device"], p["bar"]) for p in kmod["probes"])
        self.assertEqual(got, [("0:12:3:0", 16)])

    def test_the_unaligned_phase_comes_last_and_can_be_left_out(self):
        fake = Fake()
        self.run_it(fake)
        phases = []
        for c in fake.calls:
            if c[:1] == ["sysctl"] and len(c) == 2 and c[1].startswith(
                    "debug.pciebench.unaligned_loads="):
                phases.append(c[1].split("=")[1])
        # all the aligned runs (0) come before any unaligned one
        self.assertIn("0", phases)
        first_nonzero = next(i for i, v in enumerate(phases) if v != "0")
        self.assertTrue(all(v == "0" for v in phases[:first_nonzero]))
        self.assertTrue(all(v != "0" for v in phases[first_nonzero:]))
        fake2 = Fake()
        self.run_it(fake2, ["--no-unaligned"])
        for c in fake2.calls:
            if c[:1] == ["sysctl"] and len(c) == 2 and c[1].startswith(
                    "debug.pciebench.unaligned_loads="):
                self.assertEqual(c[1].split("=")[1], "0")

    def sysctl_sets(self, fake, key):
        """The values the runner wrote to a sysctl, in order."""
        return [c[1].split("=", 1)[1] for c in fake.calls
                if c[0] == "sysctl" and len(c) == SYSCTL_SET_ARGV and
                c[1].startswith(key + "=")]

    def test_the_kernel_maps_are_saved_with_the_boot(self):
        self.run_it(Fake())
        path = os.path.join(self.out, "kernel_maps.txt")
        with open(path) as f:
            self.assertEqual(f.read(), KERNEL_MAPS)
        run = run_perf.RESULT_FILES
        self.assertIn("kernel_maps.txt", run)

    def test_a_kernel_without_the_maps_has_no_file_and_the_run_goes_on(self):
        class NoMaps(Fake):
            def do_sysctl(self, args):
                if args[:2] == ["-n", "vm.pmap.kernel_maps"]:
                    return 1, "unknown oid"
                return super().do_sysctl(args)
        rc = self.run_it(NoMaps())
        self.assertEqual(rc, 0)
        self.assertFalse(os.path.exists(os.path.join(self.out,
                                                     "kernel_maps.txt")))

    def test_a_series_kernel_is_probed_without_and_with_the_kept_range(self):
        fake = Fake()
        self.run_it(fake)
        # two runs of the one BAR: off, on, in the aligned phase, then again in
        # the unaligned phase, which is last
        self.assertEqual(self.sysctl_sets(fake, KEEP_SYSCTL),
                         ["off"] * 2 + ["on"] * 2 + ["off"] * 2 + ["on"] * 2)
        kmod = json.load(open(os.path.join(self.out, "kmod.json")))
        keeps = sorted({r["keep"] for p in kmod["probes"] for r in p["runs"]})
        self.assertEqual(keeps, ["off", "on"])
        # the aligned runs of both settings come before any unaligned run
        loads = self.sysctl_sets(fake, "debug.pciebench.unaligned_loads")
        first_unaligned = next(i for i, v in enumerate(loads) if v != "0")
        self.assertTrue(all(v == "0" for v in loads[:first_unaligned]))

    def test_the_series_is_found_under_the_new_node_and_the_old(self):
        for node in (NODE_NEW, NODE_OLD):
            fake = Fake(node=node)
            self.setUp()
            self.run_it(fake)
            self.assertIn("on", self.sysctl_sets(fake, KEEP_SYSCTL), node)
            kmod = json.load(open(os.path.join(self.out, "kmod.json")))
            self.assertEqual({r["keep"] for p in kmod["probes"]
                              for r in p["runs"]}, {"off", "on"}, node)
            self.tearDown()

    def test_the_meta_records_the_knobs_of_either_node(self):
        fake = Fake(node=NODE_NEW)
        self.run_it(fake)
        asked = [" ".join(c) for c in fake.calls]
        for what in ("sysctl " + NODE_NEW, "sysctl " + NODE_OLD,
                     "kenv -q " + NODE_NEW + ".enable",
                     "kenv -q " + NODE_NEW + ".ecam_read",
                     "kenv -q " + NODE_OLD + ".enable"):
            self.assertIn(what, asked)
        meta = json.load(open(os.path.join(self.out, "meta.json")))
        for key in ("series_sysctls", "series_tunables", "bridges"):
            self.assertIn(key, meta)

    def test_a_base_kernel_is_probed_once_and_never_asked_to_keep(self):
        fake = Fake(series=False)
        self.run_it(fake)
        self.assertEqual(set(self.sysctl_sets(fake, KEEP_SYSCTL)), {"off"})
        self.assertEqual(self.sysctl_sets(fake, HOLD_SYSCTL), [])
        self.assertFalse(os.path.exists(os.path.join(self.out,
                                                     "pciebench-kept.json")))
        kmod = json.load(open(os.path.join(self.out, "kmod.json")))
        self.assertEqual({r["keep"] for p in kmod["probes"]
                          for r in p["runs"]}, {"off"})

    def test_the_tool_runs_once_more_inside_the_kept_range(self):
        fake = Fake()
        self.run_it(fake)
        self.assertTrue(os.path.exists(os.path.join(self.out,
                                                    "pciebench-kept.json")))
        holds = self.sysctl_sets(fake, HOLD_SYSCTL)
        self.assertEqual(holds, ["on", "off"])
        names = [(i, c) for i, c in enumerate(fake.calls)]
        on = next(i for i, c in names if c == ["sysctl", HOLD_SYSCTL + "=on"])
        off = next(i for i, c in names if c == ["sysctl", HOLD_SYSCTL + "=off"])
        kept = [i for i, c in names if c[0].endswith("pciebench") and
                "--no-cfg" in c]
        self.assertEqual(len(kept), 1)
        self.assertLess(on, kept[0])
        self.assertLess(kept[0], off)
        # the module is still loaded for it, and unloaded after
        unload = max(i for i, c in names if c[0] == "kldunload")
        self.assertLess(off, unload)

    def test_nothing_is_written_to_a_bar_without_the_writes_option(self):
        fake = Fake()
        self.run_it(fake)
        self.assertFalse(any("--allow-write" in c for c in fake.calls))
        self.assertNotIn("on", self.sysctl_sets(
            fake, "debug.pciebench.allow_write"))

    def compat_calls(self, fake):
        return [c for c in fake.calls if os.path.basename(c[0]) == "barcompat"]

    def test_the_compatibility_suite_runs_on_every_boot(self):
        fake = Fake()
        self.run_it(fake)
        calls = self.compat_calls(fake)
        self.assertEqual(len(calls), 1)
        self.assertEqual(calls[0], ["/x/barcompat", "--json"])
        doc = json.load(open(os.path.join(self.out, "compat.json")))
        self.assertEqual(doc["schema"]["name"], "pciebench.compat")

    def test_the_suite_is_found_beside_the_tool_or_named(self):
        fake = Fake()
        self.run_it(fake, ["--barcompat", "/elsewhere/barcompat"])
        self.assertEqual(self.compat_calls(fake)[0][0], "/elsewhere/barcompat")

    def test_the_suite_stores_only_with_the_writes_option_and_only_listed_bars(
            self):
        fake = Fake()
        self.run_it(fake)
        self.assertNotIn("--allow-write", self.compat_calls(fake)[0])
        fake = Fake()
        self.tearDown()
        self.setUp()
        self.run_it(fake, ["--writes"])
        call = self.compat_calls(fake)[0]
        allowed = [call[i + 1] for i, a in enumerate(call)
                   if a == "--allow-write"]
        self.assertEqual(allowed, ["0:12:3:0:16"])

    def test_the_suite_can_be_left_out(self):
        fake = Fake()
        self.run_it(fake, ["--no-compat"])
        self.assertEqual(self.compat_calls(fake), [])
        self.assertFalse(os.path.exists(os.path.join(self.out, "compat.json")))

    def test_a_suite_that_fails_is_recorded_and_the_next_steps_run(self):
        fake = Fake()
        fake.compat_rc = 1
        rc = self.run_it(fake)
        self.assertNotEqual(rc, 0)
        steps = {s["name"]: s["rc"] for s in json.load(
            open(os.path.join(self.out, "status.json")))["steps"]}
        self.assertNotEqual(steps["compat"], 0)
        self.assertEqual(steps["kmod"], 0)
        self.assertFalse(os.path.exists(os.path.join(self.out, "compat.json")))

    def test_the_writes_option_allows_the_listed_display_bars_only(self):
        fake = Fake()
        self.run_it(fake, ["--writes"])
        bench = [c for c in fake.calls if c[0].endswith("pciebench") and
                 "--list" not in c and "--no-cfg" not in c]
        self.assertEqual(len(bench), 1)
        allowed = [bench[0][i + 1] for i, a in enumerate(bench[0])
                   if a == "--allow-write"]
        self.assertEqual(allowed, ["0:12:3:0:16"])
        self.assertIn("on", self.sysctl_sets(fake,
                                             "debug.pciebench.allow_write"))

    def test_the_kept_runs_never_write(self):
        """A store through a Normal mapping is the case of the erratum: the
        kept range gives Normal attributes, so nothing is stored in it."""
        fake = Fake()
        self.run_it(fake, ["--writes"])
        kept = [c for c in fake.calls if c[0].endswith("pciebench") and
                "--no-cfg" in c]
        self.assertEqual(len(kept), 1)
        self.assertNotIn("--allow-write", kept[0])
        # the module is told not to store before every run with keep on
        keep = None
        seen = set()
        for c in fake.calls:
            if c[:1] != ["sysctl"] or len(c) != SYSCTL_SET_ARGV:
                continue
            key, _, value = c[1].partition("=")
            if key == "debug.pciebench.keep":
                keep = value
            elif key == "debug.pciebench.allow_write":
                seen.add((keep, value))
        # stores only with the range not kept; none with it kept
        self.assertEqual(seen, {("off", "on"), ("on", "off")})

    def test_the_module_is_unloaded_at_the_end(self):
        fake = Fake()
        self.run_it(fake)
        self.assertFalse(fake.loaded)
        self.assertEqual(fake.calls[-1][0] if fake.calls[-1][0] == "kldunload"
                         else [c[0] for c in fake.calls if c[0] == "kldunload"][-1],
                         "kldunload")

    def test_a_refused_probe_is_recorded_and_the_rest_go_on(self):
        fake = Fake(refuse_run_for="0:12:3:0")
        rc = self.run_it(fake)
        kmod = json.load(open(os.path.join(self.out, "kmod.json")))
        by = {(p["device"], p["bar"]): p for p in kmod["probes"]}
        self.assertTrue(all(r["status"] != "ok"
                            for r in by[("0:12:3:0", 16)]["runs"]))
        self.assertNotIn(("0:13:1:0", 28), by)

    def test_no_command_can_write_to_a_device(self):
        fake = Fake()
        self.run_it(fake)
        allowed = {"pciebench", "barcompat", "kldload", "kldunload", "sysctl",
                   "uname",
                   "kenv", "kldstat", "dmesg", "uptime", "hostname"}
        # The runner passes --allow-write only with its own --writes option;
        # this run has none, so no call may carry it.
        for c in fake.calls:
            self.assertIn(os.path.basename(c[0]), allowed, c)
            if os.path.basename(c[0]) == "sysctl":
                for a in c[1:]:
                    if "=" in a:
                        self.assertTrue(a.startswith("debug.pciebench."), c)
            self.assertNotIn("pciconf", c[0])
            self.assertNotIn("devctl", c[0])

    def test_no_kmod_skips_the_module(self):
        fake = Fake()
        rc = self.run_it(fake, ["--no-kmod"])
        self.assertFalse(any(c[0] == "kldload" for c in fake.calls))
        self.assertFalse(os.path.exists(os.path.join(self.out, "kmod.json")))

    def test_a_failed_step_is_recorded_and_the_exit_is_not_zero(self):
        class Bad(Fake):
            def __call__(self, cmd):
                if os.path.basename(cmd[0]) == "pciebench" and "--list" not in cmd:
                    self.calls.append(list(cmd))
                    return 1, ""
                return super().__call__(cmd)
        fake = Bad()
        rc = self.run_it(fake, ["--no-kmod"])
        self.assertNotEqual(rc, 0)
        self.assertEqual(open(os.path.join(self.out, "done")).read().strip(),
                         "failed")
        st = json.load(open(os.path.join(self.out, "status.json")))
        self.assertTrue(any(s["rc"] != 0 for s in st["steps"]))

    def test_an_existing_directory_with_results_is_refused(self):
        os.makedirs(self.out)
        open(os.path.join(self.out, "pciebench.json"), "w").write("{}")
        rc = self.run_it(Fake())
        self.assertEqual(rc, 2)


if __name__ == "__main__":
    unittest.main()
