#!/usr/bin/env python3
"""Pinned QuickJS-NG 0.16.2 x86-64 O0/O2 smoke gate (bundled sysroot)."""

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
QUICKJS_VERSION = "0.16.2"
QUICKJS_URL = (
    "https://github.com/quickjs-ng/quickjs/archive/refs/tags/v0.16.2.tar.gz"
)
QUICKJS_SHA256 = (
    "97c80625b26775a4c7ca618c004d4ea24cf99cbf867e4eba78bd927a8b23d106"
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
    tarball = cache_dir / f"quickjs-{QUICKJS_VERSION}.tar.gz"
    if tarball.exists() and sha256_file(tarball) == QUICKJS_SHA256:
        return tarball
    print(f"Downloading QuickJS-NG {QUICKJS_VERSION} from {QUICKJS_URL} ...")
    urllib.request.urlretrieve(QUICKJS_URL, tarball)
    actual = sha256_file(tarball)
    if actual != QUICKJS_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {QUICKJS_SHA256}"
        )
    return tarball


def extract_tarball(tarball: Path, dest_dir: Path) -> Path:
    with tarfile.open(tarball, "r:gz") as tf:
        tf.extractall(dest_dir)
    src_dir = dest_dir / f"quickjs-{QUICKJS_VERSION}"
    if not src_dir.is_dir():
        raise RuntimeError(f"Expected extracted directory {src_dir}")
    return src_dir


def run_cmd(
    cmd: list[str],
    cwd: Path | None = None,
    timeout: int = 120,
    capture: bool = False,
) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        cmd,
        cwd=str(cwd) if cwd else None,
        timeout=timeout,
        check=False,
        text=True,
        stdout=subprocess.PIPE if capture else None,
        stderr=subprocess.STDOUT if capture else None,
    )


def run_level(
    src_dir: Path,
    build_dir: Path,
    zerocc: Path,
    toolchain_file: Path,
    level: int,
    jobs: int,
    timeout: int,
) -> None:
    print(f"\n=== QuickJS-NG {QUICKJS_VERSION} smoke (-O{level}) ===")
    cfg = [
        "cmake",
        "-S",
        str(src_dir),
        "-B",
        str(build_dir),
        f"-DCMAKE_TOOLCHAIN_FILE={toolchain_file}",
        f"-DZEROCC_EXECUTABLE={zerocc}",
        "-DCMAKE_BUILD_TYPE=None",
        f"-DCMAKE_C_FLAGS=--bundled-sysroot -O{level}",
        "-DCMAKE_EXE_LINKER_FLAGS=--bundled-sysroot",
    ]
    res = run_cmd(cfg, timeout=timeout)
    if res.returncode != 0:
        raise RuntimeError(f"CMake configure failed at -O{level} (rc={res.returncode})")

    res = run_cmd(["cmake", "--build", str(build_dir), "-j", str(jobs)], timeout=timeout * 3)
    if res.returncode != 0:
        raise RuntimeError(f"CMake build failed at -O{level} (rc={res.returncode})")

    for exe_name in ("lre-test", "api-test", "function_source"):
        exe = build_dir / exe_name
        res = run_cmd([str(exe)], timeout=timeout)
        if res.returncode != 0:
            raise RuntimeError(f"{exe_name} failed at -O{level} (rc={res.returncode})")

    qjs = build_dir / "qjs"
    res = run_cmd([str(qjs), "-e", "console.log(1 + 2)"], timeout=timeout, capture=True)
    if res.returncode != 0 or res.stdout.strip() != "3":
        raise RuntimeError(
            f"qjs -e failed at -O{level} (rc={res.returncode}, out={res.stdout!r})"
        )

    run_test262 = build_dir / "run-test262"
    res = run_cmd([str(run_test262), "-c", "tests.conf"], cwd=src_dir, timeout=timeout)
    if res.returncode != 0:
        raise RuntimeError(f"run-test262 -c tests.conf failed at -O{level} (rc={res.returncode})")

    print(f"PASS: QuickJS-NG {QUICKJS_VERSION} (-O{level})")


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Run pinned QuickJS-NG 0.16.2 x86-64 O0/O2 smoke tests."
    )
    parser.add_argument("--source-dir", type=Path, default=None)
    parser.add_argument(
        "--cache-dir",
        type=Path,
        default=ROOT / "build" / "cache" / f"quickjs-{QUICKJS_VERSION}",
    )
    parser.add_argument("--levels", type=int, nargs="+", default=[0, 2])
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--timeout", type=int, default=120)
    parser.add_argument("--keep-build", action="store_true")
    args = parser.parse_args()

    zerocc = ROOT / "build" / "bin" / "zerocc"
    sysroot = ROOT / "build" / "sysroot" / "x86_64"
    toolchain_file = ROOT / "tools" / "toolchain" / "zerocc.cmake"
    if not zerocc.is_file():
        print(f"ERROR: missing compiler binary: {zerocc}", file=sys.stderr)
        return 1
    if not sysroot.is_dir():
        print(f"ERROR: missing bundled sysroot: {sysroot}", file=sys.stderr)
        return 1

    workdir = Path(tempfile.mkdtemp(prefix="zerocc-quickjs-smoke-"))
    try:
        if args.source_dir is not None:
            src_dir = args.source_dir.resolve()
            if not src_dir.is_dir():
                print(f"ERROR: --source-dir not found: {src_dir}", file=sys.stderr)
                return 1
        else:
            tarball = ensure_tarball(args.cache_dir)
            src_dir = extract_tarball(tarball, workdir / "src")

        for lvl in args.levels:
            build_dir = workdir / f"build-o{lvl}"
            run_level(
                src_dir=src_dir,
                build_dir=build_dir,
                zerocc=zerocc,
                toolchain_file=toolchain_file,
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
