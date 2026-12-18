"""Reference launch and compile-budget rules, without running corpus cases."""
import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

with patch.dict("os.environ", {"TORTURE_GCC": "gcc"}):
    from tools.verify import torture_run as gate


class ReferenceRuntimeTest(unittest.TestCase):
    def tearDown(self):
        gate.reference_runtime.cache_clear()

    def test_host_reference_runs_directly_without_inspection(self):
        with patch.object(gate, "HOST_TRIPLE", "x86_64-linux-gnu"), patch.object(gate, "run") as run:
            self.assertEqual(gate.reference_command(Path("/tmp/reference")), ["/tmp/reference"])
        run.assert_not_called()

    def test_bootlin_uses_matching_loader_only_for_dynamic_executable(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            lib = root / "lib"
            lib.mkdir()
            loader = lib / "ld-linux-x86-64.so.2"
            loader.touch()
            loader.chmod(0o700)
            (lib / "libc.so.6").touch()
            art = Path("/tmp/reference")
            with patch.object(gate, "HOST_TRIPLE", "x86_64-buildroot-linux-gnu"), patch.object(
                gate, "run", side_effect=[(0, "  INTERP 0x00\n", ""), (0, str(root), ""),
                                          (0, "  LOAD 0x00\n", "")]
            ) as run:
                self.assertEqual(gate.reference_command(art),
                                 [str(loader), "--library-path", str(lib), str(art)])
                self.assertEqual(gate.reference_command(art), [str(art)])
                self.assertEqual(run.call_count, 3)  # sysroot resolves once

    @patch.object(gate, "run", return_value=(0, "/nonexistent-test-sysroot", ""))
    def test_missing_paired_runtime_does_not_fall_back_to_host(self, _run):
        with self.assertRaisesRegex(RuntimeError, "matching glibc runtime is unavailable"):
            gate.reference_runtime("gcc", "x86_64-buildroot-linux-gnu")

    @patch.object(gate, "reference_command", return_value=["/tmp/reference"])
    def test_loader_error_is_not_a_legitimate_exit_one(self, _command):
        art = Path("/tmp/reference")
        err = "/tmp/reference: libc.so.6: version `GLIBC_2.38' not found (required by /tmp/reference)"
        with patch.object(gate, "run", return_value=(1, "", err)):
            with self.assertRaisesRegex(RuntimeError, "GLIBC_2.38"):
                gate.run_reference(art, 5)
        with patch.object(gate, "run", return_value=(1, "program output", "application message")):
            self.assertEqual(gate.run_reference(art, 5), (1, "program output"))

    def test_reference_environment_failure_cannot_update_baseline(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            corpus = root / "corpus"
            (corpus / "compile").mkdir(parents=True)
            (corpus / "compile" / "sample.c").write_text("int sample;\n")
            baseline = root / "baseline.json"
            baseline.write_text("unchanged")
            compiler = root / "zerocc"
            compiler.touch()
            result = {"path": "compile/sample.c", "class": "REF-ENV", "configs": {}, "note": "loader error"}
            with patch.multiple(gate, CORPUS=corpus, BASELINE_PATH=baseline, ZEROC=compiler), patch.object(
                gate, "run_one", return_value=result
            ), patch.object(sys, "argv", ["torture_run.py", "--update-baseline"]), contextlib.redirect_stdout(io.StringIO()):
                with self.assertRaises(SystemExit) as failure:
                    gate.main()
            self.assertEqual(failure.exception.code, 1)
            self.assertEqual(baseline.read_text(), "unchanged")

    def test_compile_only_timeout_scales_by_source_directive(self):
        with patch.object(gate, "BUILD_TIMEOUT", 10):
            self.assertEqual(gate.compile_only_budget({}), 10)
            self.assertEqual(gate.compile_only_budget({"timeout_factor": 4}), 40)
