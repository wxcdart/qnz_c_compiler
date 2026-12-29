#!/usr/bin/env python3
"""Fixture tests for check_claims.py (Sprint 970). Stdlib only.

Builds throwaway claim trees (and one throwaway git repo for the
landing-range mode) in a temp dir; never touches the real tree.
"""
import subprocess
import sys
import tempfile
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_claims as cc  # noqa: E402

NOW = datetime(2026, 12, 21, 18, 0, tzinfo=timezone.utc)
FAILURES = []


def check(name, condition, detail=""):
    print(f"{'ok' if condition else 'FAIL'} {name}"
          + (f" -- {detail}" if detail and not condition else ""))
    if not condition:
        FAILURES.append(name)


def claim_text(sprint, touch, okf="  - docs/okf/frontend-and-types.md",
               status="claimed", expires="2026-12-28T18:00:00+00:00",
               extra=""):
    return f"""---
sprint: {sprint}
title: Fixture sprint {sprint}
owner: Fixture lane
status: {status}
base: abc12345
claimed_at: 2026-12-21T17:00:00+00:00
expires_at: {expires}
{extra}touch:
""" + "".join(f"  - {p}\n" for p in touch) + f"""okf_impact:
{okf}
---

Fixture scope for sprint {sprint}.
"""


def make_tree(root, claims):
    (root / "in-flight").mkdir(parents=True)
    (root / "in-flight" / "README.md").write_text("# schema\n")
    (root / "src").mkdir()
    (root / "src" / "a.c").write_text("int a;\n")
    (root / "src" / "b.c").write_text("int b;\n")
    for sprint, text in claims.items():
        (root / "in-flight" / f"{sprint}.md").write_text(text)
    loaded, errors = cc.load_claims(root)
    assert not errors, errors
    (root / "IN-FLIGHT.md").write_text(cc.render_index(loaded))


def tree_errors(root):
    _, errors, warnings = cc.check_tree(root, NOW)
    return errors, warnings


def main():
    with tempfile.TemporaryDirectory() as td:
        base = Path(td)

        root = base / "pass"
        make_tree(root, {1: claim_text(1, ["src/a.c"]),
                         2: claim_text(2, ["src/b.c"])})
        errors, _ = tree_errors(root)
        check("pass: disjoint claims", not errors, str(errors))

        root = base / "overlap"
        make_tree(root, {1: claim_text(1, ["src/*.c"]),
                         2: claim_text(2, ["src/a.c"])})
        errors, _ = tree_errors(root)
        check("overlap without order fails",
              any("without landing_order" in e for e in errors), str(errors))

        root = base / "ordered"
        make_tree(root, {1: claim_text(1, ["src/*.c"],
                                       extra="landing_order: 1\n"),
                         2: claim_text(2, ["src/a.c"],
                                       extra="landing_order: 2\n")})
        errors, warnings = tree_errors(root)
        check("overlap with order warns, passes",
              not errors and any("declared order" in w for w in warnings),
              f"{errors} {warnings}")

        root = base / "expired"
        make_tree(root, {1: claim_text(
            1, ["src/a.c"], expires="2026-12-21T17:30:00+00:00")})
        errors, _ = tree_errors(root)
        check("expired active claim fails",
              any("expired" in e for e in errors), str(errors))

        root = base / "parked-expired"
        make_tree(root, {1: claim_text(
            1, ["src/a.c"], status="parked",
            expires="2026-12-21T17:30:00+00:00")})
        errors, _ = tree_errors(root)
        check("expired parked claim passes", not errors, str(errors))

        root = base / "okf-none"
        text = claim_text(1, ["src/a.c"]).replace(
            "okf_impact:\n  - docs/okf/frontend-and-types.md",
            "okf_impact: none")
        make_tree(root, {1: text})
        errors, _ = tree_errors(root)
        check("okf_impact none without reason fails",
              any("okf_none_reason" in e for e in errors), str(errors))

        root = base / "okf-none-reason"
        text = claim_text(1, ["src/a.c"]).replace(
            "okf_impact:\n  - docs/okf/frontend-and-types.md",
            'okf_impact: none\nokf_none_reason: "test tooling only"')
        make_tree(root, {1: text})
        errors, _ = tree_errors(root)
        check("okf_impact none with reason passes", not errors, str(errors))

        root = base / "drift"
        make_tree(root, {1: claim_text(1, ["src/a.c"])})
        with open(root / "IN-FLIGHT.md", "a") as fh:
            fh.write("hand edit\n")
        errors, _ = tree_errors(root)
        check("index drift fails",
              any("generated index" in e for e in errors), str(errors))

        # Plan-prose drift lint (Sprint 1390): status/expiry restated
        # in a plan doc fails; parked ratchet rows and dated history
        # (changelog) are excluded.
        root = base / "prose-drift"
        make_tree(root, {1: claim_text(1, ["src/a.c"])})
        (root / "docs").mkdir()
        (root / "docs" / "development_plan.md").write_text(
            "Sprint 917 parked, expires 2026-12-28 17:45 ET.\n")
        errors, _ = tree_errors(root)
        check("plan prose restating claim status fails",
              any("restates claim" in e for e in errors), str(errors))

        root = base / "prose-parked-rows"
        make_tree(root, {1: claim_text(1, ["src/a.c"])})
        (root / "docs").mkdir()
        (root / "docs" / "joint_hardening_plan.md").write_text(
            "Win64 ratchet down to 122 parked `compile-nest` rows.\n")
        errors, _ = tree_errors(root)
        check("parked ratchet rows pass", not errors, str(errors))

        root = base / "prose-changelog"
        make_tree(root, {1: claim_text(1, ["src/a.c"])})
        (root / "docs").mkdir()
        (root / "docs" / "CHANGELOG.md").write_text(
            "Sprint 917 parked, expires 2026-12-28 (dated history).\n")
        errors, _ = tree_errors(root)
        check("changelog prose excluded", not errors, str(errors))

        # Landing-range mode against a real (throwaway) git history.
        root = base / "range"
        make_tree(root, {1: claim_text(1, ["src/a.c"])})
        (root / "docs" / "okf").mkdir(parents=True)
        (root / "docs" / "okf" / "frontend-and-types.md").write_text("x\n")

        def git(*args):
            subprocess.run(["git", "-C", str(root),
                            "-c", "user.name=Fixture",
                            "-c", "user.email=fixture@example.invalid"]
                           + list(args), check=True, capture_output=True)

        git("init", "-q")
        git("add", "-A")
        git("commit", "-qm", "docs(coordination): claim fixture (Sprint 1)")
        first = subprocess.run(["git", "-C", str(root), "rev-parse", "HEAD"],
                               capture_output=True, text=True).stdout.strip()

        # Bad landing: code change, claim file kept.
        (root / "src" / "a.c").write_text("int a = 1;\n")
        git("add", "-A")
        git("commit", "-qm", "fix: Sprint 1 fixture change")
        errors, _ = cc.check_range(root, f"{first}..HEAD")
        check("landing without claim deletion fails",
              any("does not delete" in e for e in errors), str(errors))

        # Bad landing: claim deleted, okf page untouched.
        (root / "in-flight" / "1.md").unlink()
        loaded, _ = cc.load_claims(root)
        (root / "IN-FLIGHT.md").write_text(cc.render_index(loaded))
        git("add", "-A")
        git("commit", "-qm", "fix: Sprint 1 fixture change, take two")
        errors, _ = cc.check_range(root, "HEAD~1..HEAD")
        check("landing missing okf_impact page fails",
              any("okf_impact" in e for e in errors), str(errors))

        # Good landing in a fresh repo: claim deleted + okf page touched.
        root2 = base / "range-ok"
        make_tree(root2, {1: claim_text(1, ["src/a.c"])})
        (root2 / "docs" / "okf").mkdir(parents=True)
        (root2 / "docs" / "okf" / "frontend-and-types.md").write_text("x\n")

        def git2(*args):
            subprocess.run(["git", "-C", str(root2),
                            "-c", "user.name=Fixture",
                            "-c", "user.email=fixture@example.invalid"]
                           + list(args), check=True, capture_output=True)

        git2("init", "-q")
        git2("add", "-A")
        git2("commit", "-qm", "docs(coordination): claim fixture (Sprint 1)")
        (root2 / "src" / "a.c").write_text("int a = 1;\n")
        (root2 / "docs" / "okf" / "frontend-and-types.md").write_text("y\n")
        (root2 / "in-flight" / "1.md").unlink()
        loaded, _ = cc.load_claims(root2)
        (root2 / "IN-FLIGHT.md").write_text(cc.render_index(loaded))
        git2("add", "-A")
        git2("commit", "-qm", "fix: Sprint 1 fixture change")
        errors, _ = cc.check_range(root2, "HEAD~1..HEAD")
        check("landing deleting claim + okf page passes",
              not errors, str(errors))

    if FAILURES:
        print(f"test_check_claims: FAIL ({len(FAILURES)}: "
              f"{', '.join(FAILURES)})")
        return 1
    print("test_check_claims: PASS (13 cases)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
