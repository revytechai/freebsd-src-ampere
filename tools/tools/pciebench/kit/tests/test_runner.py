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


class Fake:
    """Stands for the commands of the host and records every one of them."""

    def __init__(self, refuse_run_for=None):
        self.calls = []
        self.sysctl = {}
        self.refuse_run_for = refuse_run_for
        self.loaded = False

    def __call__(self, cmd):
        self.calls.append(list(cmd))
        name = os.path.basename(cmd[0])
        if name == "pciebench":
            if "--list" in cmd:
                return 0, json.dumps(LIST_DOC)
            return 0, json.dumps(RESULT_DOC)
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
        self.assertEqual(steps, ["meta", "devices", "pciebench", "devperf",
                                 "kmod", "summary"])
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
        allowed = {"pciebench", "kldload", "kldunload", "sysctl", "uname",
                   "kenv", "kldstat", "dmesg", "uptime", "hostname"}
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
