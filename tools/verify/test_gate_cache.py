#!/usr/bin/env python3
"""Fixture tests for gate_cache: hit, miss, invalidation, MD-only hit."""
import datetime as dt
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gate_cache
import gate_inputs
import gate_tickets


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
        cache = Path(tmp) / "cache"
        os.environ["ZC_GATE_CACHE_DIR"] = str(cache)
        os.environ.pop("ZC_GATE_CACHE", None)
        os.environ.pop("CI", None)  # Exercise caching before testing its bypasses.
        for name in ("CFLAGS", "LDFLAGS", "BUILD_DIR", "ZC_GATE_TESTED_BASE",
                     "ZC_GATE_SCOPE", "ZC_GATE_BASE"):
            os.environ.pop(name, None)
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

        # On CI, use neither the existing entry nor a new one, even without off.
        os.environ.pop("ZC_GATE_CACHE")
        before_ci = {entry.name: entry.read_bytes() for entry in cache.iterdir()}
        os.environ["CI"] = "true"
        assert gate_cache.run_gate("test", cmd, root) == 0
        assert gate_cache.run_gate("test", cmd, root) == 0
        after_ci = {entry.name: entry.read_bytes() for entry in cache.iterdir()}
        if runs.read_text() != "xxxxxxx" or before_ci != after_ci:
            failures.append("CI did not bypass cache reads and writes")
        os.environ.pop("CI")

        # Sprint 1404: gate-control metadata is not an execution input;
        # supplying rebase evidence still hits.
        os.environ["ZC_GATE_TESTED_BASE"] = "0" * 40
        os.environ["ZC_GATE_SCOPE"] = "full"
        assert gate_cache.run_gate("test", cmd, root) == 0
        if runs.read_text() != "xxxxxxx":
            failures.append("ZC_GATE_TESTED_* invalidated cache")
        os.environ.pop("ZC_GATE_TESTED_BASE")
        os.environ.pop("ZC_GATE_SCOPE")

        # Build flags are execution inputs (Makefile CFLAGS/LDFLAGS ?=).
        os.environ["CFLAGS"] = "-O2"
        assert gate_cache.run_gate("test", cmd, root) == 0
        assert gate_cache.run_gate("test", cmd, root) == 0
        if runs.read_text() != "xxxxxxxx":
            failures.append("CFLAGS change did not invalidate exactly once")
        os.environ.pop("CFLAGS")
        os.environ["LDFLAGS"] = "-lm"
        assert gate_cache.run_gate("test", cmd, root) == 0
        if runs.read_text() != "xxxxxxxxx":
            failures.append("LDFLAGS change did not invalidate")
        os.environ.pop("LDFLAGS")
        assert gate_cache.run_gate("test", cmd, root) == 0
        if runs.read_text() != "xxxxxxxxx":
            failures.append("restored build env did not hit original entry")

        # Built compiler bytes are bound: a rebuilt artifact misses.
        compiler = root / "build" / "bin" / "zerocc"
        compiler.parent.mkdir(parents=True)
        compiler.write_bytes(b"compiler v1")
        assert gate_cache.run_gate("test", cmd, root) == 0
        assert gate_cache.run_gate("test", cmd, root) == 0
        if runs.read_text() != "xxxxxxxxxx":
            failures.append("compiler appearance did not invalidate once")
        compiler.write_bytes(b"compiler v2")
        assert gate_cache.run_gate("test", cmd, root) == 0
        if runs.read_text() != "xxxxxxxxxxx":
            failures.append("compiler byte change did not invalidate")
    if failures:
        print("FAIL: " + "; ".join(failures))
        return 1
    print("gate_cache fixture: 12/12 passed")
    return 0


def git(root, *args):
    return subprocess.check_output(["git", *args], cwd=root, text=True).strip()


def commit(root):
    git(root, "add", "--all")
    git(root, "-c", "user.name=Gate fixture", "-c", "user.email=fixture@invalid.test",
        "commit", "-qm", "fixture")


def shared_fixtures():
    source = Path(__file__).resolve().parents[2]
    with tempfile.TemporaryDirectory() as temp:
        temp = Path(temp)
        a, b, remote = (temp / name for name in ("a", "b", "tickets.git"))
        git(temp, "init", "-q", "--bare", str(remote))
        git(temp, "init", "-q", str(a))
        files = set(gate_inputs.COMMON)
        for spec in gate_inputs.SPECS:
            files.update((*spec.files, gate_inputs.VERIFY + spec.script))
            for prefix in spec.prefixes:
                files.update(git(source, "ls-files", prefix).splitlines())
        for name in files:
            dest = a / name
            dest.parent.mkdir(exist_ok=True, parents=True)
            shutil.copyfile(source / name, dest)
        (a / ".gitignore").write_text("__pycache__/\n")
        (a / "src" / "unrelated.c").write_text("int x;\n")
        commit(a)
        git(a, "remote", "add", "tickets", str(remote))
        git(temp, "clone", "-q", str(a), str(b))
        git(b, "remote", "add", "tickets", str(remote))
        before = git(a, "rev-parse", "HEAD^{tree}")
        (b / "src" / "unrelated.c").write_text("int y;\n")
        commit(b)
        assert git(b, "rev-parse", "HEAD^{tree}") != before

        def run(root, **overrides):
            env = {"PATH": os.defpath, "ZC_GATE_CACHE": "shared",
                   "ZC_GATE_RUNNER": "fixture-runner", "ZC_GATE_CACHE_REMOTE": "tickets",
                   **overrides}
            command = [sys.executable, "tools/verify/gate_cache.py", "run", "--gate",
                       "opcode-table", "--", "make", "test-opcode-table"]
            p = subprocess.run(command, cwd=root, env=env, text=True,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
            return p.returncode, p.stdout

        rc, first = run(a)
        assert rc == 0 and first.count("published ") == 8, first
        rc, second = run(b)
        assert rc == 0 and second.count("SHARED HIT ") == 8, second
        print("gatecache: eight cross-clone hits across distinct product trees")
        rc, ci = run(b, CI="1")
        assert rc == 0 and "SHARED HIT" not in ci and "published " not in ci, ci
        rc, flags = run(b, MAKEFLAGS="-j2")
        assert rc == 0 and "no proven shared closure" in flags, flags
        assert "SHARED HIT" not in flags, flags
        # Input edit confined to the contract gate and its fixture.
        contract = b / "src/zero_cc/ir/ir.c"
        contract.write_text(contract.read_text() + "\n/* green digest change */\n")
        commit(b)
        rc, mixed = run(b)
        assert rc == 0 and mixed.count("SHARED HIT ") == 6, mixed
        assert mixed.count("published ") == 2, mixed
        # A broken gate cannot be masked by old tickets or mint a pass.
        refs = git(remote, "for-each-ref", "refs/gatecache")
        readme = b / "README.md"
        readme.write_text("intentionally stale\n")
        commit(b)
        rc, failed = run(b)
        assert rc != 0 and "published " not in failed, failed
        assert git(remote, "for-each-ref", "refs/gatecache") == refs
        # Expiry, trusted format, and create-only semantics.
        tickets = gate_tickets.GitTickets(a, "tickets")
        key = "1" * 64
        now = gate_tickets.utc_now()
        assert tickets.publish("fixture", key, key, "runner-1", 30, [], now=now)
        assert not tickets.publish("fixture", key, key, "runner-2", 31, [], now=now)
        assert tickets.lookup("fixture", key, key, now=now)["runner_id"] == "runner-1"
        assert tickets.lookup("fixture", key, "2" * 64, now=now) is None
        assert tickets.lookup("fixture", key, key, now=now + dt.timedelta(days=22)) is None
        print("gatecache: selective invalidation, CI/flag bypass, failure, expiry and CAS passed")
    return 0


if __name__ == "__main__":
    sys.exit(shared_fixtures() if sys.argv[1:] == ["--shared-fixtures"] else main())
