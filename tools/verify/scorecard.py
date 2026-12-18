#!/usr/bin/env python3
"""ZeroCC Release Readiness Tiers (7.10) & Default-Readiness Scorecard (7.9).

Summarizes Alpha (A1-A6) and Default-Readiness (R1-R10) evidence
from repository artifacts and baselines. This does not run the gates.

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
R1_BASELINE = Path(ROOT) / "test/torture/baseline.json"


def summarize_r1(path):
    """Report stored conformance counts, never a live gate result."""
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError:
        return "OPEN", "missing test/torture/baseline.json"
    except (OSError, ValueError):
        return "OPEN", "unreadable or invalid test/torture/baseline.json"

    totals = data.get("totals") if isinstance(data, dict) else None
    if (not isinstance(totals, dict) or "PASS" not in totals
            or any(type(n) is not int or n < 0 for n in totals.values())):
        return "OPEN", "invalid totals in test/torture/baseline.json"
    # torture_run.py emits a sparse histogram, omitting absent classes.
    pas = totals["PASS"]
    rej = totals.get("REJECT", 0)
    mis = totals.get("MISCOMPILE", 0)
    detail = f"stored baseline: PASS={pas}, REJECT={rej}, MISCOMPILE={mis}; HEAD not tested"
    status = "BASELINE OK" if pas > 0 and not (rej or mis) else "OPEN"
    return status, detail


def main():
    ap = argparse.ArgumentParser(description="ZeroCC Release Readiness Scorecard")
    ap.add_argument("--strict", action="store_true",
                    help="Exit non-zero if any Default-Readiness row is not Green")
    args = ap.parse_args()

    r1_status, r1_detail = summarize_r1(R1_BASELINE)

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
        ("R1", "c-torture conformance (x86-64)", False, r1_detail),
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
        tag = r1_status if rid == "R1" else ("GREEN" if is_green else "OPEN")
        print(f"  {rid:<4} [{tag:<11}] {desc:<40} {detail}")

    print("=" * 72)
    print(f"Scorecard: {green_cnt}/{len(rows)} Green")
    if args.strict and green_cnt < len(rows):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
