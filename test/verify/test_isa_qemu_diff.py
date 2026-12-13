"""Runner regression tests: python3 -m unittest discover -s test/verify."""

from contextlib import redirect_stdout
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from tools.verify import isa_qemu_diff as runner


class StrictQemuTest(unittest.TestCase):
    def run_runner(self, *, extra=(), failed=None, crash=False):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            compiler = root / "zerocc"
            compiler.touch()
            (root / "plain.c").write_text("int main(void) { return 0; }\n")
            (root / "partial.c").write_text("/* isa-skip: riscv32 */\n")

            def build(reference):
                def compile_fixture(cfg, src, exe, *args):
                    value = int(failed == (cfg["target"], src.name, reference))
                    return subprocess.CompletedProcess([], value, "", "")
                return compile_fixture

            def execute(cfg, exe, timeout):
                if failed == "timeout" and exe.stem.endswith("_zc"):
                    return b"", None, True
                output = b"different" if failed == "mismatch" and exe.stem.endswith("_zc") else b"same"
                return output, -4 if crash else 0, False

            out = io.StringIO()
            argv = ["isa_qemu_diff", "--strict", "--isa", "x86_64", "riscv32", *extra]
            with (patch.object(sys, "argv", argv), patch.object(runner, "ZEROC", compiler),
                  patch.object(runner, "TEST_DIR", root), patch.object(runner, "preflight", return_value=[]),
                  patch.object(runner, "build_zerocc", side_effect=build(False)),
                  patch.object(runner, "build_ref", side_effect=build(True)),
                  patch.object(runner, "run_exe", side_effect=execute), redirect_stdout(out)):
                rc = runner.main()
            return rc, out.getvalue()

    def test_opt_out_does_not_count_as_missing(self):
        rc, out = self.run_runner()
        self.assertEqual(rc, 0)
        self.assertIn("3 ok, 0 mismatch, 0 timeout, 0 build-fail", out)
        self.assertEqual(out.count("skip(isa)"), 1)

    def test_single_isa_and_file_selection(self):
        rc, out = self.run_runner(extra=("--isa", "x86_64", "--only", "partial"))
        self.assertEqual(rc, 0)
        self.assertIn("1 ok, 0 mismatch, 0 timeout, 0 build-fail", out)
        self.assertNotIn("skip(isa)", out)

    def test_missing_selector_fails(self):
        rc, out = self.run_runner(extra=("--only", "plain", "missing"))
        self.assertEqual(rc, 1)
        self.assertIn("selectors matched no test files", out)

    def test_eligible_build_failure_does_not_reduce_expected_count(self):
        for reference in (False, True):
            with self.subTest(reference=reference):
                rc, out = self.run_runner(failed=("x86-64", "plain.c", reference))
                self.assertEqual(rc, 1)
                self.assertIn("2 ok, 0 mismatch, 0 timeout, 1 build-fail", out)
                self.assertIn("all 3 eligible comparisons", out)

    def test_timeout_mismatch_and_matching_signals_fail(self):
        for mode in ("timeout", "mismatch", "crash"):
            with self.subTest(mode=mode):
                rc, out = self.run_runner(failed=mode, crash=mode == "crash")
                self.assertEqual(rc, 1)
                self.assertIn("all 3 eligible comparisons", out)


if __name__ == "__main__":
    unittest.main()
