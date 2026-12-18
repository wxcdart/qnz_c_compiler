"""Offline reporter contract. No compiler or SQLite subprocesses."""
import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path

from tools.verify import sqlite_jit_evidence as evidence

SHA = "a" * 40
VERSION = "3.45.1 2024-01-30 16:01:20 " + "b" * 64 + " (64-bit)\n"


def trace(first="shell.c", second="sqlite3.c"):
    return "\n".join("JIT phase: " + line for line in (
        f"compile begin: {first}", f"compile end: {first}",
        f"compile begin: {second}", f"compile end: {second}",
        f"merge begin: {second}", f"merge end: {second}",
        "execute begin", "execute end",
    )) + "\n"


def specimen(**overrides):
    # Synthetic data tests schema and acceptance rules only; it is not evidence.
    return {"case": evidence.CASE, "capture_kind": "observed", "compiler_revision": SHA,
            "exit_status": 0, "stdout": VERSION, "stderr": trace(), **overrides}


class SqliteJitEvidenceTest(unittest.TestCase):
    def check_record(self, record):
        return evidence.report([record], SHA, VERSION)

    def test_positive_schema_records_expected_fields(self):
        row = self.check_record(specimen())
        self.assertEqual(row["status"], "pass")
        self.assertEqual(row["compiler_revision"], SHA)
        self.assertEqual(row["sqlite_version"], "3.45.1")
        self.assertEqual(row["source_id"], VERSION.split(" ", 1)[1].removesuffix(" (64-bit)\n"))
        self.assertEqual(row["exit_status"], 0)
        self.assertEqual(row["last_completed_jit_phase"], {"phase": "execute", "translation_unit": None})

    def test_missing_or_duplicate_records_fail(self):
        for records in ([], [specimen(), specimen()], {"record": specimen()}):
            with self.subTest(records=records):
                row = evidence.report(records, SHA, VERSION)
                self.assertEqual(row["status"], "fail")
                self.assertIn("expected exactly one record for the named case", row["reasons"])

    def test_simulation_is_never_a_pass(self):
        row = self.check_record(specimen(capture_kind="simulated"))
        self.assertEqual(row["status"], "fail")
        self.assertIn("simulated data is not project evidence", row["reasons"])

    def test_simulated_failure_preserves_last_completed_phase(self):
        row = self.check_record(specimen(capture_kind="simulated", exit_status=7, stdout="",
                                         stderr=trace().replace("JIT phase: execute end\n", "")))
        self.assertEqual(row["status"], "fail")
        self.assertEqual(row["exit_status"], 7)
        self.assertEqual(row["last_completed_jit_phase"], {"phase": "merge", "translation_unit": "sqlite3.c"})
        self.assertIn("incomplete JIT phase trace", row["reasons"])

    def test_revision_identity_exit_and_phase_errors_fail(self):
        bad_records = (
            specimen(case="other case"), specimen(exit_status=False), specimen(exit_status=1),
            specimen(compiler_revision="f" * 40), specimen(stdout=VERSION * 2),
            specimen(stdout=VERSION.replace("3.45.1", "3.46.1")),
            specimen(stderr=trace().replace("compile end: shell.c", "compile end: other/shell.c")),
            specimen(stderr=trace().replace("merge begin", "merge failed")),
            specimen(stderr=trace() + "JIT phase: execute end\n"), specimen(stderr=""),
        )
        for record in bad_records:
            with self.subTest(record=record):
                self.assertEqual(self.check_record(record)["status"], "fail")
        self.assertEqual(evidence.report([specimen()], SHA[:7], VERSION)["status"], "fail")
        self.assertEqual(evidence.report([specimen()], SHA, VERSION * 2)["status"], "fail")

    def test_healthy_driver_trace_is_valid_but_not_sqlite_evidence(self):
        healthy = trace("test/driver/hello_main.c", "test/driver/hello_impl.c")
        phase, err = evidence.read_phases(healthy, ("hello_main.c", "hello_impl.c"))
        self.assertEqual(phase["phase"], "execute")
        self.assertIsNone(err)
        self.assertEqual(self.check_record(specimen(stderr=healthy))["status"], "fail")

    def test_cli_missing_or_ambiguous_file_prints_one_failed_row(self):
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            oracle = directory / "sqlite-oracle.txt"
            oracle.write_text(VERSION)
            bad = directory / "ambiguous.json"
            bad.write_text('[{"case":"other","case":"duplicated"}]')
            for source in (directory / "missing.json", bad):
                with self.subTest(source=source), contextlib.redirect_stdout(io.StringIO()) as captured:
                    rc = evidence.main(["--records", str(source), "--oracle", str(oracle), "--revision", SHA])
                self.assertEqual(rc, 1)
                result = json.loads(captured.getvalue())
                self.assertEqual(result["case"], evidence.CASE)
                self.assertEqual(result["status"], "fail")


if __name__ == "__main__":
    unittest.main()
