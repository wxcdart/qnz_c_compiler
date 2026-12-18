"""Runner accounting regressions, without building or executing the projects."""
import contextlib
import io
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from tools.verify import project_runs as gate


class ProjectRunsTest(unittest.TestCase):
    def main_output(self, *args):
        with contextlib.redirect_stdout(io.StringIO()) as output:
            status = gate.main(list(args))
        return status, output.getvalue()

    def test_inventory_keeps_aot_when_jit_is_selected(self):
        self.assertEqual([len(gate.expected_labels(p, False)) for p in gate.PROJECT_CASES],
                         [21, 2, 3])
        expected = [name for p in gate.PROJECT_CASES for name in gate.expected_labels(p, True)]
        self.assertEqual(len(set(expected)), 52)
        self.assertIn("cjson demo [aot]", expected)
        self.assertIn("cjson demo [jit]", expected)

    @patch.object(gate, "run_cjson")
    @patch.object(gate.os.path, "exists", return_value=True)
    def test_omission_duplicate_unexpected_and_undeclared_skip_fail(self, _exists, run_cjson):
        first, second, third, *rest = gate.expected_labels("cjson", False)
        run_cjson.return_value = [(second, True, "ok"), (second, True, "ok"),
                                  (third, None, "not approved"), ("extra", True, "ok"),
                                  *((name, True, "ok") for name in rest)]
        code, output = self.main_output("--projects", "cjson")
        self.assertEqual(code, 1)
        self.assertIn(first, output)
        for detail in ("missing result", "duplicate result", "undeclared skip", "unexpected result"):
            self.assertIn(detail, output)
        self.assertIn("18/21 behavior matches (3 failures, 0 skipped, 1 unexpected)", output)

    def test_named_allowlisted_skip(self):
        name = "cjson demo [aot]"
        with patch.dict(gate.SKIP_REASONS, {name: "documented restriction"}):
            rows, extra = gate.audit_results([name], [(name, None, "documented restriction")])
        self.assertEqual(rows, [(name, None, "documented restriction")])
        self.assertFalse(extra)

    @patch.object(gate, "build_zerocc_aot", return_value=None)
    @patch.object(gate, "run_bin", return_value=(0, b"same", b""))
    @patch.object(gate, "run_jit", return_value=(0, b"same", b""))
    @patch.object(gate, "build_gcc", side_effect=["GCC reference build: exit 1"] + [None] * 20)
    @patch.object(gate.os.path, "exists", return_value=True)
    def test_reference_build_failure_still_reports_both_demo_modes(self, *_mocked):
        code, output = self.main_output("--projects", "cjson", "--jit")
        self.assertEqual(code, 1)
        for line in (line for line in output.splitlines() if "cjson demo" in line):
            self.assertIn("GCC reference build", line)
        self.assertIn("40/42 behavior matches (2 failures, 0 skipped, 0 unexpected)", output)

    @patch.object(gate, "run_zlib", side_effect=OSError("setup error"))
    @patch.object(gate.os.path, "exists", return_value=True)
    def test_project_setup_failure_has_a_row_for_each_case(self, *_mocked):
        code, output = self.main_output("--projects", "zlib", "--jit")
        self.assertEqual(code, 1)
        self.assertEqual(output.count("project setup failed"), 4)
        self.assertIn("0/4 behavior matches", output)

    @patch.object(gate.tempfile, "TemporaryDirectory", side_effect=OSError("no workspace"))
    def test_workspace_failure_still_accounts_for_all_selected_cases(self, _mocked):
        code, output = self.main_output("--projects", "cjson", "zlib")
        self.assertEqual(code, 1)
        self.assertEqual(output.count("workspace failed"), 23)
        self.assertIn("0/23 behavior matches", output)

    def test_reference_diagnostic_keeps_both_sql_errors_not_caret(self):
        message = gate.command_failure("GCC reference run", (1, b"", (
            b"Parse error: missing function\n       error here ---^\n"
            b"Parse error: unexpected token\n       error here ---^\n")))
        self.assertIn("missing function", message)
        self.assertIn("unexpected token", message)
        self.assertNotIn("error here", message)

    def test_matching_timeouts_and_matching_failures_never_pass(self):
        for rc, word in [(gate.TIMEOUT, "timed out"), (1, "exit 1")]:
            with self.subTest(rc=rc):
                ok, detail = gate.compare((rc, b"", b""), (rc, b"", b""))
                self.assertFalse(ok)
                self.assertEqual(detail.count(word), 2)

    def test_minigzip_compress_and_decompress_failures_do_not_pass(self):
        with tempfile.TemporaryDirectory() as work:
            source = Path(work, "input")
            for outcomes, expected in [
                ([(gate.TIMEOUT, b"", b"")], "compression timed out"),
                ([(0, b"zip", b""), (2, b"", b"")], "decompression: exit 2"),
                ([(0, b"zip", b""), (0, b"", b"")], "decompression produced no file"),
            ]:
                with self.subTest(expected=expected):
                    commands = iter(outcomes)
                    data, error = gate.minigzip_roundtrip(lambda _: next(commands), "gcc", work, source)
                    self.assertIsNone(data)
                    self.assertIn(expected, error)

    @patch.object(gate, "run_program", return_value=[])
    @patch.object(gate, "build_gcc", return_value=None)
    @patch.object(gate, "run_bin", return_value=(1, b"", b""))
    def test_failed_minigzip_reference_compress_has_two_named_results(self, *_mocked):
        with tempfile.TemporaryDirectory() as work:
            rows = gate.run_zlib(True, work)
        self.assertEqual([row[0] for row in rows], list(gate.labels("zlib", "minigzip", True)))
        for _, ok, detail in rows:
            self.assertFalse(ok)
            self.assertIn("gcc compression: exit 1", detail)


if __name__ == "__main__":
    unittest.main()
