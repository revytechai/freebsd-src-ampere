import os
import tempfile
import unittest

import kitpath


runcmd = kitpath.load("runcmd")

SCRIPT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                      "perf-run.sh")
EXIT_USAGE = 2


class PerfRunTest(unittest.TestCase):
    def run_sh(self, *args, home=None):
        env_cmd = ["env", "PERF_HOME=" + (home or "/nonexistent")]
        return runcmd.execute(env_cmd + ["sh", SCRIPT] + list(args))

    def test_a_label_or_tag_with_a_path_is_refused(self):
        for bad in ("../evil", "a/b", "x y", ".."):
            rc, text = self.run_sh(bad, "A")
            self.assertEqual(rc, EXIT_USAGE, bad)
            self.assertIn("LABEL", text)
            rc, text = self.run_sh("A-1", bad)
            self.assertEqual(rc, EXIT_USAGE, bad)
            self.assertIn("TAG", text)

    def test_each_option_is_passed_once(self):
        with open(SCRIPT) as f:
            text = f.read()
        for option in ("--devperf", "--inventory", "--kmod", "--pciebench"):
            self.assertEqual(text.count(option + " "), 1, option)

    def test_the_runs_of_a_test_boot_write_into_the_display_bars(self):
        with open(SCRIPT) as f:
            text = f.read()
        self.assertEqual(text.count("--writes"), 2)

    def test_a_tag_without_a_module_is_refused(self):
        with tempfile.TemporaryDirectory() as home:
            rc, text = self.run_sh("A-1", "A", home=home)
        self.assertEqual(rc, EXIT_USAGE)
        self.assertIn("no module for A", text)


if __name__ == "__main__":
    unittest.main()
