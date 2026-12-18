#!/usr/bin/env python3
"""Pinned bzip2 1.0.8 x86-64 O0/O2/O3 build + self-test smoke gate."""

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
BZIP2_VERSION = "1.0.8"
BZIP2_URL = "https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz"
BZIP2_SHA256 = (
    "ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269"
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
    tarball = cache_dir / f"bzip2-{BZIP2_VERSION}.tar.gz"
    if tarball.exists() and sha256_file(tarball) == BZIP2_SHA256:
        return tarball
    print(f"Downloading bzip2 {BZIP2_VERSION} from {BZIP2_URL} ...")
    urllib.request.urlretrieve(BZIP2_URL, tarball)
    actual = sha256_file(tarball)
    if actual != BZIP2_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {BZIP2_SHA256}"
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
    print(f"\n=== bzip2 {BZIP2_VERSION} smoke (-O{level}) ===")
    level_dir = workdir / f"bzip2-o{level}"
    if src_dir_in is not None:
        src_dir = level_dir / f"bzip2-{BZIP2_VERSION}"
        shutil.copytree(src_dir_in, src_dir)
    else:
        assert tarball is not None
        with tarfile.open(tarball, "r:gz") as tf:
            tf.extractall(level_dir)
        src_dir = level_dir / f"bzip2-{BZIP2_VERSION}"

    cmd = [
        "make",
        "-C",
        str(src_dir),
        f"-j{jobs}",
        f"CC={zerocc}",
        f"AR={zerocc} --ar",
        "RANLIB=true",
        f"CFLAGS=--bundled-sysroot -O{level} -D_FILE_OFFSET_BITS=64",
        "LDFLAGS=--bundled-sysroot",
        "test",
    ]
    res = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, check=False)
    if res.returncode != 0:
        raise RuntimeError(
            f"bzip2 -O{level} make test failed (rc={res.returncode}):\n{res.stderr}\n{res.stdout}"
        )
    print(f"PASS: bzip2 {BZIP2_VERSION} (-O{level})")


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Run pinned bzip2 1.0.8 x86-64 O0/O2/O3 smoke gate."
    )
    parser.add_argument("--source-dir", type=Path, default=None)
    parser.add_argument(
        "--cache-dir",
        type=Path,
        default=ROOT / "build" / "cache" / f"bzip2-{BZIP2_VERSION}",
    )
    parser.add_argument("--levels", type=int, nargs="+", default=[0, 2, 3])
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

    workdir = Path(tempfile.mkdtemp(prefix="zerocc-bzip2-smoke-"))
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
