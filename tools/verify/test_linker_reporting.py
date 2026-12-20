#!/usr/bin/env python3
"""Regression tests for own-linker gate reporting and dependency checks."""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools.verify import linker_tests


class LinkerReporting(unittest.TestCase):
    def setUp(self):
        linker_tests.RESULTS.clear()
        self.addCleanup(linker_tests.RESULTS.clear)

    def test_optional_tool_is_not_a_pass(self):
        out = StringIO()
        with redirect_stdout(out), patch.object(linker_tests.shutil, "which", return_value=None):
            linker_tests.case_aarch64_run("a64_ar", [])
            linker_tests.check("native", True)
            self.assertEqual(linker_tests.summarize(), 0)
            self.assertEqual(linker_tests.summarize(strict=True), 1)
        text = out.getvalue()
        self.assertIn("SKIP a64_ar  (not on PATH: qemu-aarch64-static, musl-gcc-aarch64)", text)
        self.assertNotIn("ok   a64_ar", text)
        self.assertIn("1 passed, 0 failed, 1 skipped (2 total)", text)
        self.assertIn("FAIL strict coverage", text)

    def test_real_failure_still_fails_default_mode(self):
        out = StringIO()
        with redirect_stdout(out):
            linker_tests.check("native", False, "runtime mismatch")
            self.assertEqual(linker_tests.summarize(), 1)
        self.assertIn("FAIL native  (runtime mismatch)", out.getvalue())

    def test_missing_gcc_fails_at_preflight(self):
        out = StringIO()
        def which(tool):
            return None if tool == "gcc" else f"/usr/bin/{tool}"
        with redirect_stdout(out), patch.object(linker_tests, "BIN", sys.executable), \
            patch.object(linker_tests.shutil, "which", side_effect=which):
            self.assertEqual(linker_tests.main([]), 2)
        self.assertEqual(out.getvalue().strip(), "FAIL required tools not on PATH: gcc")


if __name__ == "__main__":
    unittest.main()
