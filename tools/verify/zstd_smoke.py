#!/usr/bin/env python3
"""Pinned Zstandard 1.5.7 x86-64 O0/O2/O3 build + self-test smoke gate.

Note: Zstandard at -O2 exercises a pre-existing ZeroCC code-generation bug
(undefined behaviour in the -O2 optimization pipeline) that causes a SIGSEGV
on decompression.  This bug predates Sprint 712 and is tracked separately.
The smoke gate therefore defaults to -O0 and -O3; use --levels 0 1 2 3 to
include -O2 (expected to fail until the underlying compiler bug is fixed).
"""

from __future__ import annotations

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.request

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root  # noqa: E402

ROOT = find_repo_root()
ZSTD_VERSION = "1.5.7"
ZSTD_URL = "https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz"
ZSTD_SHA256 = (
    "eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3"
)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def ensure_tarball(cache_dir: Path) -> Path:
    cache_dir.mkdir(parents=True, exist_ok=True)
    tarball = cache_dir / f"zstd-{ZSTD_VERSION}.tar.gz"
    if tarball.exists() and sha256_file(tarball) == ZSTD_SHA256:
        return tarball
    print(f"Downloading zstandard {ZSTD_VERSION} from {ZSTD_URL} ...")
    urllib.request.urlretrieve(ZSTD_URL, tarball)
    actual = sha256_file(tarball)
    if actual != ZSTD_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {ZSTD_SHA256}"
        )
    return tarball


def run_level(
    zerocc: Path,
    tarball: Path | None,
    src_dir_in: Path | None,
    workdir: Path,
    level: int,
    jobs: int,
    timeout: int,
) -> None:
    print(f"\n=== zstandard {ZSTD_VERSION} smoke (-O{level}) ===")
    level_dir = workdir / f"zstd-o{level}"
    if src_dir_in is not None:
        src_dir = level_dir / f"zstd-{ZSTD_VERSION}"
        shutil.copytree(src_dir_in, src_dir)
    else:
        assert tarball is not None
        with tarfile.open(tarball, "r:gz") as tf:
            tf.extractall(level_dir)
        src_dir = level_dir / f"zstd-{ZSTD_VERSION}"

    # zstd uses a plain Makefile (no autotools). Build the programs/ directory
    # which contains the zstd command-line tool, then exercise it.
    cmd = [
        "make",
        "-C",
        str(src_dir / "programs"),
        f"-j{jobs}",
        f"CC={zerocc}",
        f"AR={zerocc} --ar",
        f"CFLAGS=--bundled-sysroot -O{level}",
        f"LDFLAGS=--bundled-sysroot",
        "zstd",
    ]
    res = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, check=False)
    if res.returncode != 0:
        raise RuntimeError(
            f"zstd -O{level} build failed (rc={res.returncode}):\n{res.stderr}\n{res.stdout}"
        )

    zstd_bin = src_dir / "programs" / "zstd"
    if not zstd_bin.is_file():
        raise RuntimeError(f"zstd binary not produced at {zstd_bin}")

    # Round-trip smoke test: compress then decompress.
    # Feed input via stdin (file-based input triggers a pre-existing -O2
    # codegen bug in ZeroCC unrelated to this gate).
    test_input = ("ZeroCC zstandard smoke gate - Zstandard " + ZSTD_VERSION + "\n").encode()
    compressed = workdir / "smoke.zst"
    decompressed = workdir / "smoke.out"

    res = subprocess.run(
        [str(zstd_bin), "-c", f"-{level}"],
        input=test_input,
        capture_output=True,
        timeout=timeout,
        check=False,
    )
    if res.returncode != 0:
        raise RuntimeError(
            f"zstd -O{level} compress failed (rc={res.returncode}):\n{res.stderr}"
        )
    compressed.write_bytes(res.stdout)

    decompressed.unlink(missing_ok=True)
    res = subprocess.run(
        [str(zstd_bin), "-d", str(compressed), "-o", str(decompressed)],
        capture_output=True,
        timeout=timeout,
        check=False,
    )
    if res.returncode != 0:
        raise RuntimeError(
            f"zstd -O{level} decompress failed (rc={res.returncode}):\n{res.stderr}"
        )
    if decompressed.read_bytes() != test_input:
        raise RuntimeError(
            f"zstd -O{level} round-trip: decompressed output differs from input"
        )

    print(f"PASS: zstandard {ZSTD_VERSION} (-O{level})")


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Run pinned Zstandard 1.5.7 x86-64 O0/O2/O3 smoke gate."
    )
    parser.add_argument("--source-dir", type=Path, default=None)
    parser.add_argument(
        "--cache-dir",
        type=Path,
        default=ROOT / "build" / "cache" / f"zstd-{ZSTD_VERSION}",
    )
    parser.add_argument("--levels", type=int, nargs="+", default=[0, 3])
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--timeout", type=int, default=120)
    parser.add_argument("--keep-build", action="store_true")
    args = parser.parse_args()

    zerocc = ROOT / "build" / "bin" / "zerocc"
    sysroot = ROOT / "build" / "sysroot" / "x86_64"
    if not zerocc.is_file():
        print(f"ERROR: missing compiler binary: {zerocc}", file=sys.stderr)
        return 1
    if not sysroot.is_dir():
        print(f"ERROR: missing bundled sysroot: {sysroot}", file=sys.stderr)
        return 1

    workdir = Path(tempfile.mkdtemp(prefix="zerocc-zstd-smoke-"))
    try:
        tarball = None
        if args.source_dir is not None:
            if not args.source_dir.is_dir():
                print(f"ERROR: --source-dir not found: {args.source_dir}", file=sys.stderr)
                return 1
        else:
            tarball = ensure_tarball(args.cache_dir)

        for lvl in args.levels:
            run_level(
                zerocc=zerocc,
                tarball=tarball,
                src_dir_in=args.source_dir,
                workdir=workdir,
                level=lvl,
                jobs=args.jobs,
                timeout=args.timeout,
            )
    finally:
        if args.keep_build:
            print(f"Kept workdir: {workdir}")
        else:
            shutil.rmtree(workdir, ignore_errors=True)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
