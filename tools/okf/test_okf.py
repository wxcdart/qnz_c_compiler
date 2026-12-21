#!/usr/bin/env python3
"""Fixture tests for okf.py frontmatter handling (Sprint 954).

Regression: legacy pages accumulated duplicate `timestamp:` lines because
`update` replaced only the first one and `lint` never checked for duplicate
frontmatter keys. `update` must collapse duplicates to one line, `lint` must
fail on any duplicate key, and log entries land newest-first (prepended).

Run: python3 tools/okf/test_okf.py
"""

from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

OKF = Path(__file__).resolve().parent / "okf.py"

PAGE = """---
type: Concept
title: Fixture Page
description: Fixture page for okf.py tests.
resource: fixture/page
tags: [fixture]
timestamp: 2026-01-01T00:00:00Z
timestamp: 2025-12-31T00:00:00Z
timestamp: 2025-12-30T00:00:00Z
status: active
---

# Fixture Page

See [index](./index.md) and [log](./log.md).
"""

INDEX = """---
type: Index
title: Fixture Index
description: Fixture index for okf.py tests.
resource: okf/index
tags: [index]
timestamp: 2026-01-01T00:00:00Z
status: active
---

# Fixture Index

- [Fixture Page](./page.md)
- [Log](./log.md)
"""

LOG = """---
type: Log
title: Fixture Log
description: Fixture log for okf.py tests.
resource: okf/log
tags: [log]
timestamp: 2026-01-01T00:00:00Z
timestamp: 2025-12-31T00:00:00Z
status: active
---

# Fixture Log

Newest first.

## 2026-01-01 — Older entry
- Existing entry that must stay below new ones.
"""


def run_okf(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, str(OKF), *args], capture_output=True, text=True
    )


class OkfFrontmatterTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.bundle = Path(self.tmp.name)
        (self.bundle / "index.md").write_text(INDEX, encoding="utf-8")
        (self.bundle / "page.md").write_text(PAGE, encoding="utf-8")
        (self.bundle / "log.md").write_text(LOG, encoding="utf-8")

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def test_lint_fails_on_duplicate_frontmatter_key(self) -> None:
        r = run_okf("lint", str(self.bundle))
        self.assertNotEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("Duplicate frontmatter key: timestamp", r.stdout)

    def test_update_collapses_timestamps_and_prepends_log(self) -> None:
        r = run_okf(
            "update", "page.md", "--bundle", str(self.bundle),
            "--log", "Sprint fixture entry",
        )
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

        page = (self.bundle / "page.md").read_text(encoding="utf-8")
        self.assertEqual(page.count("\ntimestamp:"), 1, page)

        log = (self.bundle / "log.md").read_text(encoding="utf-8")
        self.assertEqual(log.count("\ntimestamp:"), 1, log)
        headings = [l for l in log.splitlines() if l.startswith("## ")]
        self.assertIn("Updated `page.md`", headings[0])
        self.assertIn("Older entry", headings[1])

        # A second update must not re-duplicate anything.
        r = run_okf(
            "update", "page.md", "--bundle", str(self.bundle),
            "--log", "Second fixture entry",
        )
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        page = (self.bundle / "page.md").read_text(encoding="utf-8")
        log = (self.bundle / "log.md").read_text(encoding="utf-8")
        self.assertEqual(page.count("\ntimestamp:"), 1, page)
        self.assertEqual(log.count("\ntimestamp:"), 1, log)

        # Bundle is lint-clean once duplicates are collapsed.
        r = run_okf("lint", str(self.bundle))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("[PASS]", r.stdout)


if __name__ == "__main__":
    unittest.main(verbosity=2)
