"""Reference launch and compile-budget rules, without running corpus cases."""
import contextlib
import io
import json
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


class CompileFailureTelemetryTest(unittest.TestCase):
    CASE = "compile/sample.c"

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        compiler = root / "zerocc"
        compiler.touch()
        self.baseline = root / "baseline.json"
        self.report = root / "last_run.json"
        (root / "compile").mkdir()
        (root / self.CASE).write_text("int sample;\n")
        patches = patch.multiple(
            gate, REPO=root, CORPUS=root, BASELINE_PATH=self.baseline, ZEROC=compiler,
            WORK=root / "work", COMPILE_LEVELS=[0, 2], KEEP=False,
        )
        self.addCleanup(patches.stop)
        patches.start()

    def test_compile_status_and_stderr_do_not_change_classification(self):
        stderr = "line 1\n\nline 3\n"
        with patch.object(gate, "gcc_ref", return_value=(True, None, "", "")), patch.object(
            gate, "run", side_effect=[(1, "", stderr), (-15, "", ""), (0, "", "")]
        ):
            result = gate.run_one(self.CASE)
        self.assertEqual(result["configs"], {"O0-aot": "REJECT", "O2-aot": "REJECT"})
        self.assertEqual(result["class"], "REJECT")
        self.assertEqual(result["compile_failures"], {
            "O0-aot": {"returncode": 1, "signal": None, "stderr": stderr},
            "O2-aot": {"returncode": -15, "signal": 15, "stderr": ""},
        })

    def test_success_and_timeout_have_no_failed_exit_record(self):
        with patch.object(gate, "gcc_ref", return_value=(True, None, "", "")), patch.object(
            gate, "run", side_effect=[(0, "", ""), ("TIMEOUT", "", "")]
        ):
            result = gate.run_one(self.CASE)
        self.assertEqual(result["configs"], {"O0-aot": "OK", "O2-aot": "TIMEOUT"})
        self.assertEqual(result["class"], "TIMEOUT")
        self.assertNotIn("compile_failures", result)

    def test_report_keeps_telemetry_out_of_baseline_and_preserves_gate(self):
        basic = {"class": "REJECT", "configs": {"O0-aot": "REJECT"}, "note": ""}
        telemetry = {"O0-aot": {"returncode": -15, "signal": 15, "stderr": ""}}
        result = {"path": self.CASE, **basic, "compile_failures": telemetry}
        with patch.object(gate, "run_one", return_value=result), patch.object(
            sys, "argv", ["torture_run.py", "--update-baseline"]
        ), contextlib.redirect_stdout(io.StringIO()):
            gate.main()
        full = json.loads(self.report.read_text())
        snapshot = json.loads(self.baseline.read_text())
        self.assertEqual(full["tests"], {self.CASE: basic})
        self.assertEqual(full["compile_failures"], {self.CASE: telemetry})
        self.assertEqual(snapshot["tests"], full["tests"])
        self.assertNotIn("compile_failures", snapshot)

        snapshot["tests"][self.CASE]["class"] = "PASS"
        before = json.dumps(snapshot)
        self.baseline.write_text(before)
        with patch.object(gate, "run_one", return_value=result), patch.object(
            sys, "argv", ["torture_run.py", "--only", self.CASE]
        ), contextlib.redirect_stdout(io.StringIO()), self.assertRaises(SystemExit) as failure:
            gate.main()
        self.assertEqual(failure.exception.code, 1)
        self.assertEqual(self.baseline.read_text(), before)

    def test_heavy_merge_removes_stale_diagnostics_only_for_rerun_tests(self):
        minor = "compile/unrelated.c"
        telemetry = {"O0-aot": {"returncode": 1, "signal": None, "stderr": "detail"}}
        basic = {"class": "PASS", "configs": {"O0-aot": "OK"}, "note": ""}
        self.baseline.write_text(json.dumps({"tests": {self.CASE: basic}}))
        self.report.write_text(json.dumps({"tests": {minor: basic},
                                          "compile_failures": {self.CASE: telemetry, minor: telemetry}}))
        with patch.object(gate, "run_one", return_value={"path": self.CASE, **basic}), patch.object(
            gate, "is_heavy_test", return_value=True
        ), patch.object(sys, "argv", ["torture_run.py", "--chunk", "heavy"]), contextlib.redirect_stdout(io.StringIO()):
            gate.main()
        full = json.loads(self.report.read_text())
        self.assertEqual(full["tests"], {self.CASE: basic, minor: basic})
        self.assertEqual(full["compile_failures"], {minor: telemetry})
