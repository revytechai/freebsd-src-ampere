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
        for option in ("--devperf", "--inventory", "--kmod", "--pciebench",
                       "--barcompat"):
            self.assertEqual(text.count(option + " "), 1, option)

    def test_the_runs_of_a_test_boot_write_into_the_display_bars(self):
        with open(SCRIPT) as f:
            text = f.read()
        self.assertEqual(text.count("--writes"), 2)

    def test_the_module_build_script_refuses_a_bad_tag_and_a_missing_tree(self):
        build = os.path.join(os.path.dirname(SCRIPT), "build-kmod.sh")
        for argv in (["../evil", "/nonexistent", "/nonexistent"],
                     ["A", "/nonexistent", "/nonexistent"], []):
            rc, text = runcmd.execute(["sh", build] + argv)
            self.assertEqual(rc, EXIT_USAGE, argv)
        rc, text = runcmd.execute(["sh", build, "A", "/nonexistent",
                                   "/nonexistent", "sparc64"])
        self.assertEqual(rc, EXIT_USAGE)
        self.assertIn("architecture", text)

    def test_the_module_build_script_fails_when_no_module_comes_out(self):
        import stat
        import tempfile
        build = os.path.join(os.path.dirname(SCRIPT), "build-kmod.sh")
        self.assertTrue(os.stat(build).st_mode & stat.S_IXUSR)
        with tempfile.TemporaryDirectory() as d:
            fake_make = os.path.join(d, "make")
            with open(fake_make, "w") as f:
                f.write("#!/bin/sh\nexit 0\n")
            os.chmod(fake_make, 0o700)
            rc, text = runcmd.execute(["env", "PERF_HOME=" + d,
                                       "MAKE=" + fake_make, "sh", build, "A",
                                       d, d])
        self.assertEqual(rc, 1)
        self.assertIn("no module", text)

    def test_a_tag_without_a_module_is_refused(self):
        with tempfile.TemporaryDirectory() as home:
            rc, text = self.run_sh("A-1", "A", home=home)
        self.assertEqual(rc, EXIT_USAGE)
        self.assertIn("no module for A", text)


if __name__ == "__main__":
    unittest.main()
