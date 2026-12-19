#!/usr/bin/env python3
"""Pinned lz4 1.10.0 x86-64 O0/O2/O3 bundled-sysroot smoke gate (Sprint 820)."""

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

LZ4_VERSION = "1.10.0"
LZ4_URL = f"https://github.com/lz4/lz4/releases/download/v{LZ4_VERSION}/lz4-{LZ4_VERSION}.tar.gz"
LZ4_SHA256 = "537512904744b35e232912055ccf8ec66d768639ff3abe5788d90d792ec5f48b"

SMOKE_C = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lz4.h"
#include "lz4hc.h"

int main(void) {
    const char *msg = "ZeroCC LZ4 smoke test payload! "
                      "ZeroCC LZ4 smoke test payload! "
                      "ZeroCC LZ4 smoke test payload! "
                      "0123456789abcdef0123456789abcdef";
    int src_len = (int)strlen(msg);
    int max_dst = LZ4_compressBound(src_len);
    char *comp = (char *)malloc((size_t)max_dst);
    char *decomp = (char *)malloc((size_t)src_len + 1);
    if (!comp || !decomp) return 1;

    int comp_len = LZ4_compress_default(msg, comp, src_len, max_dst);
    if (comp_len <= 0 || comp_len >= src_len) {
        fprintf(stderr, "LZ4_compress_default failed: %d\n", comp_len);
        return 2;
    }

    int dec_len = LZ4_decompress_safe(comp, decomp, comp_len, src_len);
    if (dec_len != src_len || memcmp(msg, decomp, (size_t)src_len) != 0) {
        fprintf(stderr, "LZ4_decompress_safe mismatch: %d != %d\n", dec_len, src_len);
        return 3;
    }

    memset(decomp, 0, (size_t)src_len);
    int hc_len = LZ4_compress_HC(msg, comp, src_len, max_dst, LZ4HC_CLEVEL_DEFAULT);
    if (hc_len <= 0 || hc_len >= src_len) {
        fprintf(stderr, "LZ4_compress_HC failed: %d\n", hc_len);
        return 4;
    }

    dec_len = LZ4_decompress_safe(comp, decomp, hc_len, src_len);
    if (dec_len != src_len || memcmp(msg, decomp, (size_t)src_len) != 0) {
        fprintf(stderr, "LZ4_decompress_safe(HC) mismatch: %d != %d\n", dec_len, src_len);
        return 5;
    }

    free(comp);
    free(decomp);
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
        if got != LZ4_SHA256:
            raise RuntimeError(f"SHA-256 mismatch for {explicit}: {got} != {LZ4_SHA256}")
        return explicit

    cache_dir.mkdir(parents=True, exist_ok=True)
    tarball = cache_dir / f"lz4-{LZ4_VERSION}.tar.gz"
    if tarball.is_file() and sha256_file(tarball) == LZ4_SHA256:
        return tarball

    urllib.request.urlretrieve(LZ4_URL, tarball)
    got = sha256_file(tarball)
    if got != LZ4_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(f"Downloaded SHA-256 mismatch: {got} != {LZ4_SHA256}")
    return tarball


def run(cmd: list[str], cwd: Path) -> None:
    proc = subprocess.run(cmd, cwd=str(cwd), capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(
            f"Command failed ({proc.returncode}): {' '.join(cmd)}\n"
            f"STDOUT:\n{proc.stdout[-2000:]}\nSTDERR:\n{proc.stderr[-2000:]}"
        )


def test_opt_level(tarball: Path, opt: int) -> None:
    with tempfile.TemporaryDirectory(prefix=f"lz4_o{opt}_") as tmp:
        tmp_path = Path(tmp)
        run(["tar", "-xzf", str(tarball), "-C", str(tmp_path)], cwd=tmp_path)
        lib_dir = tmp_path / f"lz4-{LZ4_VERSION}" / "lib"

        run(
            [
                "make",
                "-j4",
                f"CC={ZEROCC}",
                f"CFLAGS=--bundled-sysroot -O{opt}",
                "liblz4.a",
            ],
            cwd=lib_dir,
        )

        smoke_c = tmp_path / "smoke.c"
        smoke_bin = tmp_path / "smoke"
        smoke_c.write_text(SMOKE_C)

        run(
            [
                str(ZEROCC),
                "--bundled-sysroot",
                f"-O{opt}",
                f"-I{lib_dir}",
                str(smoke_c),
                str(lib_dir / "liblz4.a"),
                "-o",
                str(smoke_bin),
            ],
            cwd=tmp_path,
        )
        run([str(smoke_bin)], cwd=tmp_path)
        print(f"[PASS] lz4 {LZ4_VERSION} x86-64 -O{opt} (build + compress/decompress/HC)")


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
