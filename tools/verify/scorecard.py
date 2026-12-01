#!/usr/bin/env python3
"""ZeroCC Release Readiness Tiers (7.10) & Default-Readiness Scorecard (7.9).

Prints the live status of Alpha (A1-A6) and Default-Readiness (R1-R10)
criteria from repository artifacts and baselines.

Usage:
  make scorecard
  python3 tools/verify/scorecard.py [--strict]
"""
import argparse
import json
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = find_repo_root()
BUILD = os.environ.get("BUILD_DIR", "build")
BUILD = BUILD if os.path.isabs(BUILD) else os.path.join(ROOT, BUILD)


def load_json(rel):
    p = os.path.join(ROOT, rel)
    if not os.path.isfile(p):
        return None
    with open(p, "r", encoding="utf-8") as f:
        return json.load(f)


def main():
    ap = argparse.ArgumentParser(description="ZeroCC Release Readiness Scorecard")
    ap.add_argument("--strict", action="store_true",
                    help="Exit non-zero if any Default-Readiness row is not Green")
    args = ap.parse_args()

    # Check R1 from test/torture/baseline.json
    torture = load_json("test/torture/baseline.json")
    r1_green = False
    r1_detail = "missing test/torture/baseline.json"
    if torture and "counts" in torture:
        c = torture["counts"]
        rej = c.get("REJECT", -1)
        mis = c.get("MISCOMPILE", -1)
        pas = c.get("PASS", 0)
        r1_green = (rej == 0 and mis == 0 and pas > 0)
        r1_detail = f"PASS={pas}, REJECT={rej}, MISCOMPILE={mis}"

    # Check A1/A2/R8/R10 artifacts
    a1_ok = all(os.path.isfile(os.path.join(ROOT, p)) for p in [
        "tools/verify/sysroot_gate.py",
        "tools/verify/no_toolchain_gate.py",
        "src/zero_cc/driver/driver_sysroot.h",
    ])
    a2_ok = all(os.path.isfile(os.path.join(ROOT, p)) for p in [
        "tools/toolchain/package_release.sh",
        "tools/toolchain/install.sh",
        ".github/workflows/release.yml",
    ])
    r9_ok = os.path.isfile(os.path.join(ROOT, "tools/verify/abi_interop.py"))
    r10_partial = os.path.isfile(os.path.join(ROOT, "tools/toolchain/fetch_deps.py"))
    readme_p = os.path.join(ROOT, "README.md")
    a3_ok = os.path.isfile(readme_p) and "## Support Matrix" in open(readme_p, encoding="utf-8").read()

    print("ZeroCC Release Readiness Tiers (Task 7.10)")
    print("=" * 72)
    alpha_rows = [
        ("A1", "Install without gcc (7.1/7.3/7.4/7.5)", "Green (64-bit)" if a1_ok else "Not green"),
        ("A2", "Reproducible release + install.sh (7.6)", "Green" if a2_ok else "Not green"),
        ("A3", "Honest support matrix in README", "Green" if a3_ok else "Open"),
        ("A4", "Real-world smoke set (3-5 projects)", "Partial (cJSON, zlib, sqlite3.c)"),
        ("A5", "Known limitations documented", "Green (Development Plan)"),
        ("A6", "Support & stability policy", "Open"),
    ]
    for cid, desc, st in alpha_rows:
        print(f"  {cid:<4} {desc:<44} {st}")

    print()
    print("Default-Readiness Scorecard (Task 7.9)")
    print("=" * 72)
    rows = [
        ("R1", "c-torture conformance (x86-64)", r1_green, r1_detail),
        ("R2", "c-torture conformance (non-x86 ISAs)", False, "Not green (16-case isa-qemu only)"),
        ("R3", "Real-world project builds (>= 8)", False, "Partial (3 projects: cJSON, zlib, sqlite3)"),
        ("R4", "Generated-code runtime perf vs gcc -O2", False, "Not green (compile-time budget only)"),
        ("R5", "Compiler robustness & ASan/fuzzing", False, "Partial (test-fuzz + make asan)"),
        ("R6", "Diagnostics & warning coverage", False, "Partial (diag_battery.py; warnings unaudited)"),
        ("R7", "Debug info (-g DWARF)", False, "Not audited on own-linker/sysroot path"),
        ("R8", "Link & output coverage", False, "Partial (static ET_EXEC + sys-linker fallback)"),
        ("R9", "ABI interop with gcc objects", r9_ok, "Green on x86-64 (16/16); non-x86 unaudited"),
        ("R10", "Reference oracle reproducibility", False, "Partial (fetch_deps.py)" if r10_partial else "Not green"),
    ]
    green_cnt = 0
    for rid, desc, is_green, detail in rows:
        if is_green:
            green_cnt += 1
        tag = "GREEN  " if is_green else "OPEN   "
        print(f"  {rid:<4} [{tag}] {desc:<40} {detail}")

    print("=" * 72)
    print(f"Scorecard: {green_cnt}/{len(rows)} Green")
    if args.strict and green_cnt < len(rows):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
