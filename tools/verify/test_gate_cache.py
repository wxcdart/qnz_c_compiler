#!/usr/bin/env python3
"""Fixture tests for gate_cache: hit, miss, invalidation, MD-only hit."""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gate_cache


def make_repo(tmp):
    root = Path(tmp)
    subprocess.run(["git", "init", "-q", str(root)], check=True)
    (root / "src").mkdir()
    (root / "src" / "a.c").write_text("int main(void){return 0;}\n")
    (root / "Makefile").write_text("all:\n\t@true\n")
    (root / "README.md").write_text("docs\n")
    (root / "include").mkdir()
    (root / "include" / "zero_cc.h").write_text("#define X 1\n")
    (root / "in-flight").mkdir()
    (root / "in-flight" / "999.md").write_text("claim\n")
    return root


def main():
    failures = []
    with tempfile.TemporaryDirectory() as tmp:
        root = make_repo(tmp)
        os.environ["ZC_GATE_CACHE_DIR"] = str(Path(tmp) / "cache")
        os.environ.pop("ZC_GATE_CACHE", None)
        runs = Path(tmp) / "runs"
        cmd = [sys.executable, "-c",
               f"open({str(runs)!r},'a').write('x');"
               "print('Results: 3/3 passed, 0 failed')"]

        # miss then hit: command runs once
        assert gate_cache.run_gate("test", cmd, root) == 0
        assert gate_cache.run_gate("test", cmd, root) == 0
        if runs.read_text() != "x":
            failures.append(f"hit re-ran command: {runs.read_text()!r}")

        # MD + claim-file change still hits
        (root / "README.md").write_text("docs v2\n")
        (root / "in-flight" / "999.md").write_text("claim v2\n")
        assert gate_cache.run_gate("test", cmd, root) == 0
        if runs.read_text() != "x":
            failures.append("MD/claim change invalidated cache")

        # code change invalidates
        (root / "src" / "a.c").write_text("int main(void){return 1;}\n")
        assert gate_cache.run_gate("test", cmd, root) == 0
        if runs.read_text() != "xx":
            failures.append("code change did not invalidate")

        # header-only change invalidates (include/ is a build input)
        (root / "include" / "zero_cc.h").write_text("#define X 2\n")
        assert gate_cache.run_gate("test", cmd, root) == 0
        if runs.read_text() != "xxx":
            failures.append("include/ change did not invalidate")

        # different gate name is a different entry
        assert gate_cache.run_gate("driver", cmd, root) == 0
        if runs.read_text() != "xxxx":
            failures.append("gate name not part of key")

        # failures are not cached
        bad = [sys.executable, "-c", "raise SystemExit(1)"]
        assert gate_cache.run_gate("test", bad, root) == 1
        assert gate_cache.run_gate("test", bad, root) == 1

        # bypass runs every time
        os.environ["ZC_GATE_CACHE"] = "off"
        assert gate_cache.run_gate("test", cmd, root) == 0
        if runs.read_text() != "xxxxx":
            failures.append("ZC_GATE_CACHE=off did not bypass")
    if failures:
        print("FAIL: " + "; ".join(failures))
        return 1
    print("gate_cache fixture: 7/7 passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
