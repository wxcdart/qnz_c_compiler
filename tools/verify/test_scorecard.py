#!/usr/bin/env python3
"""Focused tests for the scorecard's recorded R1 evidence."""

import json
from pathlib import Path
import tempfile
import unittest

from scorecard import summarize_r1


class ScorecardR1Test(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.baseline = Path(directory.name) / "baseline.json"

    def summarize(self, data):
        self.baseline.write_text(json.dumps(data), encoding="utf-8")
        return summarize_r1(self.baseline)

    def test_sparse_current_schema(self):
        status, detail = self.summarize({"totals": {"PASS": 3813, "SKIP-UB": 1}})
        self.assertEqual(status, "BASELINE OK")
        self.assertIn("PASS=3813, REJECT=0, MISCOMPILE=0", detail)
        self.assertIn("HEAD not tested", detail)

    def test_nonzero_bad_buckets_or_no_pass_stay_open(self):
        for counts in ({"PASS": 7, "REJECT": 1}, {"PASS": 7, "MISCOMPILE": 1}, {"PASS": 0}):
            with self.subTest(counts=counts):
                status, _ = self.summarize({"totals": counts})
                self.assertEqual(status, "OPEN")

    def test_absent_file(self):
        self.assertEqual(summarize_r1(self.baseline), ("OPEN", "missing test/torture/baseline.json"))

    def test_invalid_totals_do_not_look_missing_or_green(self):
        for data in ({"counts": {"PASS": 7}}, {"totals": []}, {"totals": {}},
                     {"totals": {"PASS": True}}, {"totals": {"PASS": 1, "REJECT": -1}}, []):
            with self.subTest(data=data):
                status, detail = self.summarize(data)
                self.assertEqual(status, "OPEN")
                self.assertIn("invalid totals", detail)

    def test_bad_json_stays_open(self):
        self.baseline.write_text("{", encoding="utf-8")
        status, detail = summarize_r1(self.baseline)
        self.assertEqual(status, "OPEN")
        self.assertIn("unreadable or invalid", detail)


if __name__ == "__main__":
    unittest.main()
