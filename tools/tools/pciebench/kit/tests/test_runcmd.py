import unittest

import kitpath


runcmd = kitpath.load("runcmd")


class RunCmdTest(unittest.TestCase):
    def test_output_and_status(self):
        self.assertEqual(runcmd.execute(["echo", "hi"]), (0, "hi\n"))
        rc, text = runcmd.execute(["sh", "-c", "echo out; echo err >&2; exit 3"])
        self.assertEqual(rc, 3)
        self.assertIn("out", text)
        self.assertIn("err", text)

    def test_a_missing_command_is_127(self):
        rc, text = runcmd.execute(["no-such-command-pciebench"])
        self.assertEqual(rc, runcmd.EXIT_NOT_FOUND)
        self.assertTrue(text)

    def test_a_command_gets_no_input(self):
        self.assertEqual(runcmd.execute(["cat"]), (0, ""))

    def test_a_signal_is_a_failure(self):
        rc, _ = runcmd.execute(["sh", "-c", "kill -9 $$"])
        self.assertNotEqual(rc, 0)

    def test_large_output_does_not_block(self):
        rc, text = runcmd.execute(["sh", "-c", "yes x 2>/dev/null | head -c 400000"])
        self.assertEqual((rc, len(text)), (0, 400000))


if __name__ == "__main__":
    unittest.main()
