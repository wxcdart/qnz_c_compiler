#!/usr/bin/env python3
"""Pinned libuv 1.49.2 x86-64 O0/O2/O3 bundled-sysroot smoke gate (Sprint 796)."""

from __future__ import annotations

import argparse
import hashlib
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = find_repo_root()
ZEROCC = ROOT / "build" / "bin" / "zerocc"
SYSROOT = ROOT / "build" / "sysroot" / "x86_64"

LIBUV_VERSION = "1.49.2"
LIBUV_URL = f"https://dist.libuv.org/dist/v{LIBUV_VERSION}/libuv-v{LIBUV_VERSION}.tar.gz"
LIBUV_SHA256 = "8c10706bd2cf129045c42b94799a92df9aaa75d05f07e99cf083507239bae5a8"

SMOKE_C = r"""
#include <stdio.h>
#include "uv.h"

static int timer_hits = 0;
static int idle_hits = 0;

static void on_timer(uv_timer_t *handle) {
    timer_hits++;
    uv_close((uv_handle_t *)handle, NULL);
}

static void on_idle(uv_idle_t *handle) {
    idle_hits++;
    if (idle_hits >= 3) {
        uv_idle_stop(handle);
        uv_close((uv_handle_t *)handle, NULL);
    }
}

int main(void) {
    uv_loop_t loop;
    if (uv_loop_init(&loop) != 0) {
        fprintf(stderr, "uv_loop_init failed\n");
        return 1;
    }

    uv_timer_t timer;
    uv_idle_t idle;
    uv_timer_init(&loop, &timer);
    uv_idle_init(&loop, &idle);

    uv_timer_start(&timer, on_timer, 5, 0);
    uv_idle_start(&idle, on_idle);

    uv_run(&loop, UV_RUN_DEFAULT);
    if (uv_loop_close(&loop) != 0) {
        fprintf(stderr, "uv_loop_close failed\n");
        return 2;
    }

    if (timer_hits != 1 || idle_hits != 3) {
        fprintf(stderr, "callback mismatch: timer=%d idle=%d\n", timer_hits, idle_hits);
        return 3;
    }
    return 0;
}
"""


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def ensure_tarball(cache_dir: Path, explicit: Path | None) -> Path:
    if explicit is not None:
        if not explicit.is_file():
            raise FileNotFoundError(f"Tarball not found: {explicit}")
        got = sha256_file(explicit)
        if got != LIBUV_SHA256:
            raise RuntimeError(f"SHA-256 mismatch for {explicit}: {got} != {LIBUV_SHA256}")
        return explicit

    cache_dir.mkdir(parents=True, exist_ok=True)
    tarball = cache_dir / f"libuv-v{LIBUV_VERSION}.tar.gz"
    if tarball.is_file() and sha256_file(tarball) == LIBUV_SHA256:
        return tarball

    urllib.request.urlretrieve(LIBUV_URL, tarball)
    got = sha256_file(tarball)
    if got != LIBUV_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(f"Downloaded SHA-256 mismatch: {got} != {LIBUV_SHA256}")
    return tarball


def run(cmd: list[str], cwd: Path) -> None:
    proc = subprocess.run(cmd, cwd=str(cwd), capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(
            f"Command failed ({proc.returncode}): {' '.join(cmd)}\n"
            f"STDOUT:\n{proc.stdout[-2000:]}\nSTDERR:\n{proc.stderr[-2000:]}"
        )


def test_opt_level(tarball: Path, opt: int) -> None:
    with tempfile.TemporaryDirectory(prefix=f"libuv_o{opt}_") as tmp:
        tmp_path = Path(tmp)
        run(["tar", "-xzf", str(tarball), "-C", str(tmp_path)], cwd=tmp_path)
        src_dir = tmp_path / f"libuv-v{LIBUV_VERSION}"
        bld_dir = tmp_path / "build"

        run(
            [
                "cmake",
                "-S",
                str(src_dir),
                "-B",
                str(bld_dir),
                f"-DCMAKE_C_COMPILER={ZEROCC}",
                f"-DCMAKE_C_FLAGS=--bundled-sysroot -O{opt}",
                "-DCMAKE_EXE_LINKER_FLAGS=--bundled-sysroot",
                "-DBUILD_TESTING=OFF",
                "-DLIBUV_BUILD_SHARED=OFF",
            ],
            cwd=tmp_path,
        )
        run(["cmake", "--build", str(bld_dir), "-j4", "--target", "uv_a"], cwd=tmp_path)

        smoke_c = tmp_path / "smoke.c"
        smoke_bin = tmp_path / "smoke"
        smoke_c.write_text(SMOKE_C)

        inc_dir = src_dir / "include"
        lib_a = bld_dir / "libuv.a"
        run(
            [
                str(ZEROCC),
                "--bundled-sysroot",
                f"-O{opt}",
                f"-I{inc_dir}",
                str(smoke_c),
                str(lib_a),
                "-lpthread",
                "-o",
                str(smoke_bin),
            ],
            cwd=tmp_path,
        )
        run([str(smoke_bin)], cwd=tmp_path)
        print(f"[PASS] libuv {LIBUV_VERSION} x86-64 -O{opt} (build + loop/timer/idle)")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tarball", type=Path, default=None)
    ap.add_argument("--levels", nargs="+", type=int, default=[0, 2, 3])
    args = ap.parse_args()

    if not ZEROCC.is_file():
        print(f"Missing compiler: {ZEROCC}", file=sys.stderr)
        return 1
    if not SYSROOT.is_dir():
        print(f"Missing sysroot: {SYSROOT} (run 'make sysroot-x86_64')", file=sys.stderr)
        return 1

    cache_dir = Path("/tmp/zerocc_tarball_cache")
    tarball = ensure_tarball(cache_dir, args.tarball)
    for opt in args.levels:
        test_opt_level(tarball, opt)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
