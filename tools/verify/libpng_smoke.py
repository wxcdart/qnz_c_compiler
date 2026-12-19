#!/usr/bin/env python3
"""Pinned libpng 1.6.44 (+ zlib 1.3.1) x86-64 O0/O2/O3 bundled-sysroot smoke gate (Sprint 823)."""

from __future__ import annotations

import argparse
import hashlib
import os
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

ZLIB_VERSION = "1.3.1"
ZLIB_URL = f"https://zlib.net/fossils/zlib-{ZLIB_VERSION}.tar.gz"
ZLIB_SHA256 = "9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23"

LIBPNG_VERSION = "1.6.44"
LIBPNG_URL = f"https://download.sourceforge.net/libpng/libpng-{LIBPNG_VERSION}.tar.xz"
LIBPNG_SHA256 = "60c4da1d5b7f0aa8d158da48e8f8afa9773c1c8baa5d21974df61f1886b8ce8e"

SMOKE_C = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "png.h"

typedef struct {
    unsigned char *data;
    size_t size;
    size_t cap;
    size_t pos;
} MemBuf;

static void write_cb(png_structp png_ptr, png_bytep data, png_size_t length) {
    MemBuf *b = (MemBuf *)png_get_io_ptr(png_ptr);
    if (b->size + length > b->cap) {
        size_t ncap = (b->cap ? b->cap * 2 : 1024);
        while (ncap < b->size + length) ncap *= 2;
        b->data = (unsigned char *)realloc(b->data, ncap);
        b->cap = ncap;
    }
    memcpy(b->data + b->size, data, length);
    b->size += length;
}

static void flush_cb(png_structp png_ptr) { (void)png_ptr; }

static void read_cb(png_structp png_ptr, png_bytep data, png_size_t length) {
    MemBuf *b = (MemBuf *)png_get_io_ptr(png_ptr);
    if (b->pos + length > b->size) png_error(png_ptr, "EOF");
    memcpy(data, b->data + b->pos, length);
    b->pos += length;
}

int main(void) {
    const int W = 4, H = 4;
    unsigned char src[4][4 * 3];
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            src[y][x * 3 + 0] = (unsigned char)(x * 60 + y * 10);
            src[y][x * 3 + 1] = (unsigned char)(y * 50 + 20);
            src[y][x * 3 + 2] = (unsigned char)((x + y) * 30);
        }
    }

    MemBuf buf = {0};
    png_structp wp = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop wi = png_create_info_struct(wp);
    if (!wp || !wi || setjmp(png_jmpbuf(wp))) return 1;
    png_set_write_fn(wp, &buf, write_cb, flush_cb);
    png_set_IHDR(wp, wi, (png_uint_32)W, (png_uint_32)H, 8, PNG_COLOR_TYPE_RGB,
                 PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_bytep wrows[4] = { src[0], src[1], src[2], src[3] };
    png_set_rows(wp, wi, wrows);
    png_write_png(wp, wi, PNG_TRANSFORM_IDENTITY, NULL);
    png_destroy_write_struct(&wp, &wi);

    if (buf.size < 8 || png_sig_cmp(buf.data, 0, 8) != 0) return 2;

    png_structp rp = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop ri = png_create_info_struct(rp);
    if (!rp || !ri || setjmp(png_jmpbuf(rp))) return 3;
    png_set_read_fn(rp, &buf, read_cb);
    png_read_png(rp, ri, PNG_TRANSFORM_IDENTITY, NULL);
    if (png_get_image_width(rp, ri) != (png_uint_32)W ||
        png_get_image_height(rp, ri) != (png_uint_32)H) return 4;
    png_bytepp rrows = png_get_rows(rp, ri);
    for (int y = 0; y < H; y++) {
        if (memcmp(rrows[y], src[y], (size_t)(W * 3)) != 0) return 5 + y;
    }
    png_destroy_read_struct(&rp, &ri, NULL);
    free(buf.data);
    return 0;
}
"""


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def ensure_tarball(cache_dir: Path, name: str, url: str, expected_sha: str, explicit: Path | None) -> Path:
    if explicit is not None:
        if not explicit.is_file():
            raise FileNotFoundError(f"Tarball not found: {explicit}")
        got = sha256_file(explicit)
        if got != expected_sha:
            raise RuntimeError(f"SHA-256 mismatch for {explicit}: {got} != {expected_sha}")
        return explicit

    cache_dir.mkdir(parents=True, exist_ok=True)
    tarball = cache_dir / name
    if tarball.is_file() and sha256_file(tarball) == expected_sha:
        return tarball

    urllib.request.urlretrieve(url, tarball)
    got = sha256_file(tarball)
    if got != expected_sha:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(f"Downloaded SHA-256 mismatch: {got} != {expected_sha}")
    return tarball


def run(cmd: list[str], cwd: Path, env: dict[str, str] | None = None) -> None:
    proc = subprocess.run(cmd, cwd=str(cwd), env=env, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(
            f"Command failed ({proc.returncode}): {' '.join(cmd)}\n"
            f"STDOUT:\n{proc.stdout[-2000:]}\nSTDERR:\n{proc.stderr[-2000:]}"
        )


def test_opt_level(zlib_tb: Path, png_tb: Path, opt: int) -> None:
    with tempfile.TemporaryDirectory(prefix=f"libpng_o{opt}_") as tmp:
        tmp_path = Path(tmp)
        run(["tar", "-xzf", str(zlib_tb), "-C", str(tmp_path)], cwd=tmp_path)
        run(["tar", "-xJf", str(png_tb), "-C", str(tmp_path)], cwd=tmp_path)
        zlib_dir = tmp_path / f"zlib-{ZLIB_VERSION}"
        png_dir = tmp_path / f"libpng-{LIBPNG_VERSION}"

        env = os.environ.copy()
        env["CC"] = str(ZEROCC)
        env["CFLAGS"] = f"--bundled-sysroot -O{opt}"
        env["LDFLAGS"] = "--bundled-sysroot"

        run(["./configure", "--static"], cwd=zlib_dir, env=env)
        run(["make", "-j4", "libz.a"], cwd=zlib_dir, env=env)

        png_env = env.copy()
        png_env["CPPFLAGS"] = f"-I{zlib_dir}"
        png_env["LDFLAGS"] = f"--bundled-sysroot -L{zlib_dir}"
        run(["./configure", "--disable-shared", "--disable-hardware-optimizations"], cwd=png_dir, env=png_env)
        run(["make", "-j4", "libpng16.la"], cwd=png_dir, env=png_env)

        smoke_c = tmp_path / "smoke.c"
        smoke_bin = tmp_path / "smoke"
        smoke_c.write_text(SMOKE_C)

        run(
            [
                str(ZEROCC),
                "--bundled-sysroot",
                f"-O{opt}",
                f"-I{png_dir}",
                f"-I{zlib_dir}",
                str(smoke_c),
                str(png_dir / ".libs" / "libpng16.a"),
                str(zlib_dir / "libz.a"),
                "-lm",
                "-o",
                str(smoke_bin),
            ],
            cwd=tmp_path,
        )
        run([str(smoke_bin)], cwd=tmp_path)
        print(f"[PASS] libpng {LIBPNG_VERSION} x86-64 -O{opt} (build + PNG encode/decode)")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tarball", type=Path, default=None)
    ap.add_argument("--zlib-tarball", type=Path, default=None)
    ap.add_argument("--levels", nargs="+", type=int, default=[0, 2, 3])
    args = ap.parse_args()

    if not ZEROCC.is_file():
        print(f"Missing compiler: {ZEROCC}", file=sys.stderr)
        return 1
    if not SYSROOT.is_dir():
        print(f"Missing sysroot: {SYSROOT} (run 'make sysroot-x86_64')", file=sys.stderr)
        return 1

    cache_dir = Path("/tmp/zerocc_tarball_cache")
    zlib_tb = ensure_tarball(cache_dir, f"zlib-{ZLIB_VERSION}.tar.gz", ZLIB_URL, ZLIB_SHA256, args.zlib_tarball)
    png_tb = ensure_tarball(cache_dir, f"libpng-{LIBPNG_VERSION}.tar.xz", LIBPNG_URL, LIBPNG_SHA256, args.tarball)
    for opt in args.levels:
        test_opt_level(zlib_tb, png_tb, opt)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
