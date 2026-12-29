#!/usr/bin/env python3
"""Gate-result cache: skip re-running a gate on an unchanged code tree.

Key = SHA-256 over the contents of code-relevant tracked files
(src/, zero_rt/, python/, test/, tools/, include/, third_party/,
Makefile, simd_regression_baseline.json) + gate name +
command + toolchain fingerprint (cc/python versions, ZC_* execution env,
Makefile build variables such as CFLAGS/LDFLAGS, built compiler bytes,
uname). Gate-control metadata (ZC_GATE_TESTED_*, ZC_GATE_SCOPE,
ZC_GATE_BASE, cache mode/runner) is not an execution input and is
excluded, so supplying rebase evidence cannot invalidate a result.
Markdown, docs/, and in-flight/ claim files are excluded, so a rebase
over docs/claim movement hits the cache and cites the stored counts
instead of re-running. Only successful (rc=0) runs are stored.

Cache lives outside the repo: $ZC_GATE_CACHE_DIR or
~/.cache/zerocc-gates. Set ZC_GATE_CACHE=off to bypass entirely
(CI exact-tree runs should bypass or use a fresh cache dir).

Shared mode is opt-in for audited sub-gates only (see verification guide).
Usage: gate_cache.py run --gate test -- python3 tools/verify/test_runner.py
"""
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

CODE_PREFIXES = ("src/", "zero_rt/", "python/", "test/", "tools/",
                 "include/", "third_party/")
CODE_FILES = ("Makefile", "simd_regression_baseline.json")
COUNT_RE = re.compile(r"(\d+/\d+ (?:passed|driver tests passed)|Results: .*|"
                      r"\d+/\d+ .*passed.*)")


def repo_root():
    out = subprocess.run(["git", "rev-parse", "--show-toplevel"],
                         capture_output=True, text=True)
    if out.returncode == 0:
        return Path(out.stdout.strip())
    return Path(__file__).resolve().parent.parent.parent


def _git(root, *args):
    out = subprocess.run(["git", "-C", str(root), *args],
                         capture_output=True, text=True)
    return out.stdout if out.returncode == 0 else ""


def code_files(root):
    """Tracked + untracked (not ignored) code-relevant files, sorted."""
    names = _git(root, "ls-files", "--cached", "--others",
                 "--exclude-standard").splitlines()
    return sorted(n for n in names
                  if n in CODE_FILES or n.startswith(CODE_PREFIXES))


def tree_key(root, gate, cmd):
    # Clean tracked files contribute their git blob id (no content read,
    # so a hit stays fast even with third_party/ in the key); dirty or
    # untracked files are hashed by content.
    blobs = {}
    for line in _git(root, "ls-files", "-s").splitlines():
        meta, _, name = line.partition("\t")
        parts = meta.split()
        if len(parts) >= 2:
            blobs[name] = parts[1]
    dirty = set(_git(root, "diff", "--name-only").splitlines())
    h = hashlib.sha256()
    h.update(gate.encode() + b"\0" + "\0".join(cmd).encode() + b"\0")
    for name in code_files(root):
        h.update(name.encode() + b"\0")
        if name in blobs and name not in dirty:
            h.update(b"blob:" + blobs[name].encode())
        else:
            try:
                h.update((root / name).read_bytes())
            except OSError:
                h.update(b"<missing>")
        h.update(b"\0")
    return h.hexdigest()


# Makefile variables declared with ?= : environment values change the
# build, so they are execution inputs. Unset means the Makefile default,
# whose text is already in the tree key.
BUILD_ENV = ("BUILD_DIR", "CC", "CFLAGS", "HOST_GCC", "LDFLAGS",
             "OBJ_DIR", "SYSROOT_CC", "TEST_BIN_DIR", "ZC_BIN", "ZC_CC",
             "ZC_DFP_CC", "ZC_DFP_TEST_CC")
# Gate-control metadata, not execution inputs (Sprint 1404): rebase
# evidence and cache plumbing must not invalidate cached results.
GATE_CONTROL_ENV = ("ZC_GATE_BASE", "ZC_GATE_CACHE", "ZC_GATE_CACHE_DIR",
                    "ZC_GATE_CACHE_REMOTE", "ZC_GATE_RUNNER",
                    "ZC_GATE_SCOPE")


def _is_gate_control(name):
    return name in GATE_CONTROL_ENV or name.startswith("ZC_GATE_TESTED_")


def compiler_digest(root):
    """SHA-256 of the built compiler bytes, or a marker when absent.

    build/ is excluded from the tree key, so without this a rebuilt
    artifact (different flags, stale branch) could reuse results the
    current binary never produced.
    """
    build_dir = Path(os.environ.get("BUILD_DIR", "build"))
    if not build_dir.is_absolute():
        build_dir = Path(root) / build_dir
    try:
        h = hashlib.sha256()
        with (build_dir / "bin" / "zerocc").open("rb") as handle:
            for block in iter(lambda: handle.read(1024 * 1024), b""):
                h.update(block)
        return h.hexdigest()
    except OSError:
        return "absent"


def toolchain_fingerprint(root=None):
    root = root or repo_root()
    parts = [platform.platform(), sys.version.split()[0]]
    for tool in ("cc", "gcc", "python3"):
        try:
            out = subprocess.run([tool, "--version"], capture_output=True,
                                 text=True, timeout=10)
            parts.append((out.stdout or out.stderr).splitlines()[0])
        except (OSError, subprocess.TimeoutExpired, IndexError):
            parts.append(f"{tool}:absent")
    parts += [f"{k}={v}" for k, v in sorted(os.environ.items())
              if k.startswith("ZC_") and not _is_gate_control(k)]
    parts += [f"{k}={os.environ[k]}" for k in BUILD_ENV
              if k in os.environ and not k.startswith("ZC_")]
    parts.append(f"zerocc_sha256={compiler_digest(root)}")
    return hashlib.sha256("\0".join(parts).encode()).hexdigest()[:16]


def cache_dir():
    d = os.environ.get("ZC_GATE_CACHE_DIR")
    return Path(d) if d else Path.home() / ".cache" / "zerocc-gates"


def extract_counts(text):
    return [m.group(1).strip() for m in COUNT_RE.finditer(text)][-3:]


def run_shared(gate, cmd, root):
    """Return None for a full, uncached fallback when closure isn't proven."""
    import gate_inputs as inputs
    from gate_tickets import GitTickets, ID

    runner = os.environ.get("ZC_GATE_RUNNER", "")
    if (gate != "opcode-table" or cmd != ["make", "test-opcode-table"]
            or not ID.fullmatch(runner)):
        return None
    if any(os.environ.get(name) for name in (
            "MAKEFLAGS", "MFLAGS", "MAKEFILES", "GNUMAKEFLAGS", "PYTHONHOME",
            "PYTHONPATH", "PYTHONUSERBASE", "LD_PRELOAD", "LD_LIBRARY_PATH", "LD_AUDIT")):
        return None
    make = shutil.which("make")
    python = shutil.which("python3")
    if not make or not python or Path(python).resolve() != Path(sys.executable).resolve():
        return None
    env = {"PATH": os.defpath, "LC_ALL": "C.UTF-8", "TZ": "UTC"}
    if not shutil.which("make", path=env["PATH"]) or (
            Path(make).resolve() != Path(shutil.which("make", path=env["PATH"])).resolve()):
        return None
    try:
        head = inputs.git(root, "rev-parse", "HEAD").decode("ascii").strip()
        if inputs.git(root, "status", "--porcelain=v1", "--untracked-files=all"):
            return None
        entries = inputs.tree_members(root, head)
        provisional = [inputs.input_set(entries, spec, "") for spec in inputs.SPECS]
        all_members = {name for _, members in provisional for name in members}
        inputs.check_inputs(root, entries, all_members)
        effective = subprocess.run([make, "--no-print-directory", "-n", *cmd[1:]],
                                   cwd=root, check=True, capture_output=True,
                                   text=True, timeout=12)
        if effective.stderr or effective.stdout.splitlines() != [s.recipe() for s in inputs.SPECS]:
            return None
        toolchain = inputs.tool_identity(env)
        current = [inputs.input_set(entries, spec, toolchain) for spec in inputs.SPECS]
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        reason = str(exc) if isinstance(exc, inputs.Unproven) else type(exc).__name__
        print(f"[gate-cache] closure check failed: {reason}", flush=True)
        return None
    tickets = GitTickets(root, os.environ.get("ZC_GATE_CACHE_REMOTE", "origin"))
    pending = []
    try:
        for spec, (digest, members) in zip(inputs.SPECS, current):
            ticket = tickets.lookup(spec.gate, digest, toolchain)
            if ticket:
                print(f"[gate-cache] SHARED HIT {spec.gate} key={digest[:12]} "
                      f"runner={ticket['runner_id']} at {ticket['timestamp']}: "
                      + "; ".join(ticket["counts"] or ["rc=0"]), flush=True)
                continue
            with tempfile.TemporaryDirectory(prefix="zc-gate-") as temp:
                isolated = Path(temp)
                inputs.snapshot(root, isolated, members)
                start = time.perf_counter()
                proc = subprocess.run([python, "-S", "-B", inputs.VERIFY + spec.script, *spec.args],
                                      cwd=isolated, env=env, stdout=subprocess.PIPE,
                                      stderr=subprocess.STDOUT, text=True, timeout=60)
                print(proc.stdout, end="", flush=True)
                if proc.returncode != 0:
                    return None  # Re-run canonical gate, even if the snapshot differs.
                pending.append((spec.gate, digest, int((time.perf_counter() - start) * 1000),
                                extract_counts(proc.stdout)))
        if inputs.git(root, "rev-parse", "HEAD").decode("ascii").strip() != head or (
                inputs.git(root, "status", "--porcelain=v1", "--untracked-files=all")):
            return None
        inputs.check_inputs(root, entries, all_members)
    except (OSError, ValueError, subprocess.SubprocessError) as exc:
        reason = str(exc) if isinstance(exc, inputs.Unproven) else type(exc).__name__
        print(f"[gate-cache] closure check failed: {reason}", flush=True)
        return None
    for name, digest, duration, counts in pending:
        if tickets.publish(name, digest, toolchain, runner, duration, counts):
            print(f"[gate-cache] published {name} key={digest[:12]}", flush=True)
    return 0


def run_gate(gate, cmd, root=None):
    root = root or repo_root()
    mode = os.environ.get("ZC_GATE_CACHE")
    if mode == "off" or os.environ.get("CI"):
        return subprocess.run(cmd, cwd=root).returncode
    if mode == "shared":
        result = run_shared(gate, cmd, root)
        if result is not None:
            return result
        print(f"[gate-cache] no proven shared closure for {gate}; running uncached", flush=True)
        return subprocess.run(cmd, cwd=root).returncode
    key = tree_key(root, gate, cmd) + "-" + toolchain_fingerprint(root)
    entry = cache_dir() / f"{gate}-{key}.json"
    if entry.is_file():
        try:
            data = json.loads(entry.read_text())
            print(f"[gate-cache] HIT {gate} key={key[:12]} "
                  f"cached {data['when']} in {data['duration_s']:.1f}s: "
                  + "; ".join(data["counts"] or ["rc=0"]))
            return 0
        except (ValueError, KeyError, OSError):
            pass  # corrupt entry: fall through and re-run
    start = time.perf_counter()
    proc = subprocess.run(cmd, cwd=root, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True)
    sys.stdout.write(proc.stdout)
    duration = time.perf_counter() - start
    if proc.returncode == 0:
        entry.parent.mkdir(parents=True, exist_ok=True)
        entry.write_text(json.dumps({
            "gate": gate, "key": key, "rc": 0, "duration_s": duration,
            "when": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
            "counts": extract_counts(proc.stdout),
        }, indent=1))
        print(f"[gate-cache] stored {gate} key={key[:12]} "
              f"({duration:.1f}s)")
    return proc.returncode


def main(argv):
    if len(argv) < 5 or argv[1] != "run" or argv[2] != "--gate" \
            or "--" not in argv:
        print(__doc__, file=sys.stderr)
        return 2
    gate = argv[3]
    cmd = argv[argv.index("--") + 1:]
    return run_gate(gate, cmd)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
