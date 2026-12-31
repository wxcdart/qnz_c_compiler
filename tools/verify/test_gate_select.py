#!/usr/bin/env python3
"""Fixture for gate_select.select (Sprint 983 decision table)."""
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gate_select import parse_claim_touch, select

SELECTOR = Path(__file__).with_name("gate_select.py").resolve()


def check_rebase(repo):
    def git(*args):
        r = subprocess.run(["git", *args], cwd=repo, capture_output=True,
                           text=True, check=True)
        return r.stdout.strip()

    def write(name, text):
        p = repo / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)
        return p

    def commit(name):
        git("add", "--all")
        git("commit", "-m", name)
        return git("rev-parse", "HEAD")

    git("init", "-q", "-b", "main")
    git("config", "user.name", "Gate Fixture")
    git("config", "user.email", "fixture@example.invalid")
    git("config", "core.filemode", "true")
    write(".gitignore", "build/\n")
    write("README.md", "This file feeds opcode-table checks.\n")
    write("docs/CHANGELOG.md", "Changelog\n")
    write("in-flight/100.md", "Claim\n")
    write("src/job.c", "int old;\n")
    compiler = write("build/bin/zerocc", "same artifact\n")
    sha = hashlib.sha256(compiler.read_bytes()).hexdigest()
    old_base = commit("base")
    git("switch", "-c", "candidate")
    write("src/job.c", "int changed;\n")
    tested = commit("tested candidate")
    env = dict(os.environ)
    for key in ("ZC_GATE_CACHE", "ZC_GATE_SCOPE", "BUILD_DIR", "ZC_GATE_TESTED_BASE",
                "ZC_GATE_TESTED_HEAD", "ZC_GATE_TESTED_COMPILER_SHA"):
        env.pop(key, None)

    def choose(base, expected, *, with_proof=True, sha_override=None, off=False, scope="auto",
               catching=None, base_only=False):
        if base_only:
            opts = ["--tested-base", old_base]
        elif with_proof:
            opts = ["--tested-base", old_base, "--tested-head", tested,
                    "--tested-compiler-sha", sha_override or sha]
        else:
            opts = []
        proc = subprocess.run([sys.executable, str(SELECTOR), "--base", base,
                               "--print", "--scope", scope, *opts], cwd=repo,
                              env={**env, **({"ZC_GATE_CACHE": "off"} if off else {})},
                              capture_output=True, text=True)
        if expected == "reject":
            assert proc.returncode == 2, (proc.stdout, proc.stderr)
        else:
            assert proc.returncode == 0 and f"scope={expected} " in proc.stdout, (
                expected, proc.stdout, proc.stderr)
            if catching:
                assert catching in proc.stdout, proc.stdout

    def rebase_from(base):
        git("switch", "candidate")
        git("reset", "--hard", tested)
        git("rebase", "--onto", base, old_base)

    git("switch", "main")
    write("docs/CHANGELOG.md", "Changelog with release notes\n")
    write("in-flight/101.md", "Other claim\n")
    inert = commit("inert incoming")
    rebase_from(inert)
    choose(inert, "none")
    choose(inert, "none", scope="none")
    # Sprint 1403: rebased candidate, no tested-base evidence -> the
    # incoming set is unknowable, fail closed to full. Tested base
    # alone (no inert trio) restores classification: incoming is the
    # inert docs/claim movement, so abbrev.
    choose(inert, "full", with_proof=False)
    choose(inert, "abbrev", base_only=True)
    choose(inert, "reject", scope="none", with_proof=False)
    choose(inert, "reject", scope="none", off=True)
    choose(inert, "abbrev", off=True)
    choose(inert, "abbrev", sha_override="f" * 64)
    write("new input with spaces", "must not be ignored\n")
    choose(inert, "abbrev")
    (repo / "new input with spaces").unlink()
    compiler.unlink()
    choose(inert, "abbrev")
    write("build/bin/zerocc", "same artifact\n")
    write("src/added_after_gate.c", "int not_tested;\n")
    commit("candidate changes after gates")
    choose(inert, "abbrev")

    for name, action, want, catching in (
        ("makefile", lambda: write("Makefile", "all:\n"), "full", None),
        ("header", lambda: write("include/input.h", "/* new */\n"), "full", None),
        ("driver", lambda: write("src/zero_cc/driver/link_pipeline.c", "int touched;\n"),
         "full", None),
        ("readme", lambda: write("README.md", "Generated input changed\n"), "abbrev",
         "make test-opcode-table"),
        ("asset", lambda: write("docs/unproven asset.png", "unknown input\n"), "abbrev", None),
        ("claim executable", lambda: (repo / "in-flight/100.md").chmod(0o755), "abbrev", None),
        ("claim symlink", lambda: ((repo / "in-flight/100.md").unlink(),
                                   (repo / "in-flight/100.md").symlink_to("../src/job.c")),
         "abbrev", None),
        ("rename from prose", lambda: git("mv", "docs/CHANGELOG.md", "src/new.md"),
         "abbrev", None),
    ):
        git("switch", "main")
        git("reset", "--hard", old_base)
        action()
        base = commit(name)
        rebase_from(base)
        choose(base, want, catching=catching)
        # Without tested-base evidence every rebased candidate fails
        # closed, including the shared-header case that previously
        # classified abbrev on an empty incoming set.
        choose(base, "full", with_proof=False)
    return 19 + 8

CASES = [
    # Paths alone do not prove inertness.
    ((["docs/okf/log.md", "in-flight/983.md"], [], []), "abbrev"),
    # disjoint code change, no incoming -> abbrev
    ((["src/zero_cc/jit/compile.c"], ["src/zero_cc/jit/*.c"], []), "abbrev"),
    # disjoint incoming -> abbrev
    ((["src/zero_cc/jit/compile.c"], [], ["src/zero_cc/ir/lowering/binop.c"]),
     "abbrev"),
    # incoming intersects changed -> full
    ((["src/zero_cc/ir/lowering/call.c"], [],
      ["src/zero_cc/ir/lowering/call.c"]), "full"),
    # incoming matches claim touch glob -> full
    ((["src/zero_cc/jit/compile.c"], ["src/zero_cc/jit/*.c"],
      ["src/zero_cc/jit/compile_unit.c"]), "full"),
    # shared header / Makefile / registry -> full
    ((["src/zero_cc/types/global_vars.h"], [], []), "full"),
    ((["Makefile"], [], []), "full"),
    ((["src/zero_cc/ir/hosted_ir_registry.tsv"], [], []), "full"),
    ((["tools/verify/driver_tests.py"], [], []), "full"),
    # incoming shared header -> full
    ((["src/zero_cc/jit/compile.c"], [], ["include/zero_cc.h"]), "full"),
]


def main():
    bad = 0
    for (changed, touch, incoming), want in CASES:
        scope, _ = select(changed, touch, incoming)
        if scope != want:
            print(f"FAIL changed={changed} touch={touch} "
                  f"incoming={incoming}: got {scope}, want {want}")
            bad += 1
    # claim touch parsing shares check_claims' parser (Sprint 1405):
    # block, inline, and quoted forms all yield the same globs.
    for text in ("---\ntouch:\n  - src/a.c\n  - 'src/b.h'\n---\n",
                 "---\ntouch: [src/a.c, 'src/b.h']\n---\n",
                 '---\ntouch: ["src/a.c", "src/b.h"]\n---\n'):
        got = parse_claim_touch(text)
        if got != ["src/a.c", "src/b.h"]:
            print(f"FAIL parse_claim_touch {text!r}: got {got}")
            bad += 1
    if parse_claim_touch("not a claim\n") != ["**"]:
        print("FAIL parse_claim_touch unparsable: want fail-closed **")
        bad += 1
    # unknown incoming (rebased, no tested base) fails closed
    scope, _ = select(["src/zero_cc/jit/compile.c"], unknown_incoming=True)
    if scope != "full":
        print(f"FAIL unknown_incoming: got {scope}, want full")
        bad += 1
    # catching-gate selection by changed path and by touch glob
    _, gates = select(["src/zero_cc/linker/linker.c"])
    if "make test-baremetal" not in gates:
        print(f"FAIL catching linker: {gates}")
        bad += 1
    _, gates = select(["src/zero_cc/jit/compile.c"], ["src/zero_cc/parser/*.c"])
    if "python3 tools/verify/diag_battery.py" not in gates:
        print(f"FAIL catching touch parser: {gates}")
        bad += 1
    _, gates = select(["src/zero_cc/opt/opt_gvn.c"])
    if "make test-opt-contracts" not in gates:
        print(f"FAIL catching opt contracts: {gates}")
        bad += 1
    _, gates = select(["src/zero_cc/ir/addr_mat.h"])
    if "make test-pic" not in gates:
        print(f"FAIL catching pic stage1: {gates}")
        bad += 1
    with tempfile.TemporaryDirectory(prefix="gate-select-") as path:
        rebase_cases = check_rebase(Path(path))
    total = len(CASES) + 9 + rebase_cases
    print(f"gate_select fixture: {total - bad}/{total} passed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
