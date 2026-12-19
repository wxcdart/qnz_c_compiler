#!/usr/bin/env python3
"""Pinned jansson 2.14 x86-64 O0/O2/O3 bundled-sysroot smoke gate (Sprint 821)."""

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

JANSSON_VERSION = "2.14"
JANSSON_URL = f"https://github.com/akheron/jansson/releases/download/v{JANSSON_VERSION}/jansson-{JANSSON_VERSION}.tar.gz"
JANSSON_SHA256 = "5798d010e41cf8d76b66236cfb2f2543c8d082181d16bc3085ab49538d4b9929"

SMOKE_C = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jansson.h"

static int check_auto(void) {
    json_error_t err;
    json_auto_t *root = json_loads("{\"name\":\"zerocc\",\"ver\":2,\"ok\":true}", 0, &err);
    if (!root) {
        fprintf(stderr, "json_loads failed: %s\n", err.text);
        return 1;
    }
    const char *name = json_string_value(json_object_get(root, "name"));
    json_int_t ver = json_integer_value(json_object_get(root, "ver"));
    int ok = json_is_true(json_object_get(root, "ok"));
    if (!name || strcmp(name, "zerocc") != 0 || ver != 2 || !ok) {
        fprintf(stderr, "json field mismatch\n");
        return 2;
    }
    char *dumped = json_dumps(root, JSON_COMPACT | JSON_SORT_KEYS);
    if (!dumped || strcmp(dumped, "{\"name\":\"zerocc\",\"ok\":true,\"ver\":2}") != 0) {
        fprintf(stderr, "json_dumps mismatch: %s\n", dumped ? dumped : "(null)");
        free(dumped);
        return 3;
    }
    free(dumped);
    return 0;
}

int main(void) {
    return check_auto();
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
        if got != JANSSON_SHA256:
            raise RuntimeError(f"SHA-256 mismatch for {explicit}: {got} != {JANSSON_SHA256}")
        return explicit

    cache_dir.mkdir(parents=True, exist_ok=True)
    tarball = cache_dir / f"jansson-{JANSSON_VERSION}.tar.gz"
    if tarball.is_file() and sha256_file(tarball) == JANSSON_SHA256:
        return tarball

    urllib.request.urlretrieve(JANSSON_URL, tarball)
    got = sha256_file(tarball)
    if got != JANSSON_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(f"Downloaded SHA-256 mismatch: {got} != {JANSSON_SHA256}")
    return tarball


def run(cmd: list[str], cwd: Path, env: dict[str, str] | None = None) -> None:
    proc = subprocess.run(cmd, cwd=str(cwd), env=env, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(
            f"Command failed ({proc.returncode}): {' '.join(cmd)}\n"
            f"STDOUT:\n{proc.stdout[-2000:]}\nSTDERR:\n{proc.stderr[-2000:]}"
        )


def test_opt_level(tarball: Path, opt: int) -> None:
    with tempfile.TemporaryDirectory(prefix=f"jansson_o{opt}_") as tmp:
        tmp_path = Path(tmp)
        run(["tar", "-xzf", str(tarball), "-C", str(tmp_path)], cwd=tmp_path)
        src_dir = tmp_path / f"jansson-{JANSSON_VERSION}"

        env = os.environ.copy()
        env["CC"] = str(ZEROCC)
        env["CFLAGS"] = f"--bundled-sysroot -O{opt}"
        env["LDFLAGS"] = "--bundled-sysroot"

        run(["./configure", "--disable-shared"], cwd=src_dir, env=env)
        run(["make", "-j4"], cwd=src_dir, env=env)

        smoke_c = tmp_path / "smoke.c"
        smoke_bin = tmp_path / "smoke"
        smoke_c.write_text(SMOKE_C)

        inc_dir = src_dir / "src"
        lib_a = src_dir / "src" / ".libs" / "libjansson.a"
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
        print(f"[PASS] jansson {JANSSON_VERSION} x86-64 -O{opt} (build + json_loads/auto/dumps)")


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
