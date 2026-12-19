#!/usr/bin/env python3
"""Pinned mpdecimal (libmpdec) 4.0.0 x86-64 O0/O2/O3 bundled-sysroot smoke gate (Sprint 794)."""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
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

MPDEC_VERSION = "4.0.0"
MPDEC_URL = f"https://www.bytereef.org/software/mpdecimal/releases/mpdecimal-{MPDEC_VERSION}.tar.gz"
MPDEC_SHA256 = "942445c3245b22730fd41a67a7c5c231d11cb1b9936b9c0f76334fb7d0b4468c"

SMOKE_C = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mpdecimal.h"

int main(void) {
    mpd_context_t ctx;
    mpd_init(&ctx, 34);

    mpd_t *a = mpd_new(&ctx);
    mpd_t *b = mpd_new(&ctx);
    mpd_t *c = mpd_new(&ctx);
    mpd_t *res = mpd_new(&ctx);

    mpd_set_string(a, "12345678901234567890.123456789", &ctx);
    mpd_set_string(b, "98765432109876543210.987654321", &ctx);
    mpd_add(res, a, b, &ctx);
    char *s = mpd_to_sci(res, 1);
    if (strcmp(s, "111111111011111111101.111111110") != 0) {
        fprintf(stderr, "add mismatch: %s\n", s);
        return 1;
    }
    mpd_free(s);

    mpd_set_string(a, "2", &ctx);
    mpd_sqrt(res, a, &ctx);
    s = mpd_to_sci(res, 1);
    if (strncmp(s, "1.414213562373095048801688724209698", 35) != 0) {
        fprintf(stderr, "sqrt mismatch: %s\n", s);
        return 2;
    }
    mpd_free(s);

    mpd_set_string(a, "3.5", &ctx);
    mpd_set_string(b, "4.2", &ctx);
    mpd_set_string(c, "1.3", &ctx);
    mpd_fma(res, a, b, c, &ctx);
    s = mpd_to_sci(res, 1);
    if (strcmp(s, "16.00") != 0) {
        fprintf(stderr, "fma mismatch: %s\n", s);
        return 3;
    }
    mpd_free(s);

    mpd_del(a);
    mpd_del(b);
    mpd_del(c);
    mpd_del(res);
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
        if got != MPDEC_SHA256:
            raise RuntimeError(f"SHA-256 mismatch for {explicit}: {got} != {MPDEC_SHA256}")
        return explicit

    cache_dir.mkdir(parents=True, exist_ok=True)
    tarball = cache_dir / f"mpdecimal-{MPDEC_VERSION}.tar.gz"
    if tarball.is_file() and sha256_file(tarball) == MPDEC_SHA256:
        return tarball

    urllib.request.urlretrieve(MPDEC_URL, tarball)
    got = sha256_file(tarball)
    if got != MPDEC_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(f"Downloaded SHA-256 mismatch: {got} != {MPDEC_SHA256}")
    return tarball


def run(cmd: list[str], cwd: Path, env: dict[str, str] | None = None) -> None:
    proc = subprocess.run(cmd, cwd=str(cwd), env=env, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(
            f"Command failed ({proc.returncode}): {' '.join(cmd)}\n"
            f"STDOUT:\n{proc.stdout[-2000:]}\nSTDERR:\n{proc.stderr[-2000:]}"
        )


def test_opt_level(tarball: Path, opt: int) -> None:
    with tempfile.TemporaryDirectory(prefix=f"libmpdec_o{opt}_") as tmp:
        tmp_path = Path(tmp)
        run(["tar", "-xzf", str(tarball), "-C", str(tmp_path)], cwd=tmp_path)
        src_dir = tmp_path / f"mpdecimal-{MPDEC_VERSION}"

        env = os.environ.copy()
        env["CC"] = str(ZEROCC)
        env["CFLAGS"] = f"--bundled-sysroot -O{opt}"
        env["LDFLAGS"] = "--bundled-sysroot"
        env["MACHINE"] = "ansi64"

        run(["./configure", "--disable-cxx", "--disable-shared"], cwd=src_dir, env=env)
        run(["make", "-j4"], cwd=src_dir, env=env)

        smoke_c = tmp_path / "smoke.c"
        smoke_bin = tmp_path / "smoke"
        smoke_c.write_text(SMOKE_C)

        inc_dir = src_dir / "libmpdec"
        lib_a = inc_dir / "libmpdec.a"
        run(
            [
                str(ZEROCC),
                "--bundled-sysroot",
                f"-O{opt}",
                f"-I{inc_dir}",
                str(smoke_c),
                str(lib_a),
                "-o",
                str(smoke_bin),
            ],
            cwd=tmp_path,
        )
        run([str(smoke_bin)], cwd=tmp_path)
        print(f"[PASS] libmpdec {MPDEC_VERSION} x86-64 -O{opt} (build + add/sqrt/fma)")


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
