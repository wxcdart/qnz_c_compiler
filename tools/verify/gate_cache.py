#!/usr/bin/env python3
"""Gate-result cache: skip re-running a gate on an unchanged code tree.

Key = SHA-256 over the contents of code-relevant tracked files
(src/, zero_rt/, python/, test/, tools/, include/, third_party/,
Makefile, simd_regression_baseline.json) + gate name +
command + toolchain fingerprint (cc/python versions, ZC_* env, uname).
Markdown, docs/, and in-flight/ claim files are excluded, so a rebase
over docs/claim movement hits the cache and cites the stored counts
instead of re-running. Only successful (rc=0) runs are stored.

Cache lives outside the repo: $ZC_GATE_CACHE_DIR or
~/.cache/zerocc-gates. Set ZC_GATE_CACHE=off to bypass entirely
(CI exact-tree runs should bypass or use a fresh cache dir).

Usage: gate_cache.py run --gate test -- python3 tools/verify/test_runner.py
"""
import hashlib
import json
import os
import platform
import re
import subprocess
import sys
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


def toolchain_fingerprint():
    parts = [platform.platform(), sys.version.split()[0]]
    for tool in ("cc", "gcc", "python3"):
        try:
            out = subprocess.run([tool, "--version"], capture_output=True,
                                 text=True, timeout=10)
            parts.append((out.stdout or out.stderr).splitlines()[0])
        except (OSError, subprocess.TimeoutExpired, IndexError):
            parts.append(f"{tool}:absent")
    parts += [f"{k}={v}" for k, v in sorted(os.environ.items())
              if k.startswith("ZC_") and k != "ZC_GATE_CACHE_DIR"]
    return hashlib.sha256("\0".join(parts).encode()).hexdigest()[:16]


def cache_dir():
    d = os.environ.get("ZC_GATE_CACHE_DIR")
    return Path(d) if d else Path.home() / ".cache" / "zerocc-gates"


def extract_counts(text):
    return [m.group(1).strip() for m in COUNT_RE.finditer(text)][-3:]


def run_gate(gate, cmd, root=None):
    root = root or repo_root()
    if os.environ.get("ZC_GATE_CACHE") == "off":
        return subprocess.run(cmd, cwd=root).returncode
    key = tree_key(root, gate, cmd) + "-" + toolchain_fingerprint()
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
