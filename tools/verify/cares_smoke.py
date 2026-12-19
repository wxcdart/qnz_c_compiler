#!/usr/bin/env python3
"""Pinned c-ares 1.34.4 x86-64 O0/O2/O3 bundled-sysroot smoke gate (Sprint 822)."""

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

CARES_VERSION = "1.34.4"
CARES_URL = f"https://github.com/c-ares/c-ares/releases/download/v{CARES_VERSION}/c-ares-{CARES_VERSION}.tar.gz"
CARES_SHA256 = "fa38dbed659ee4cc5a32df5e27deda575fa6852c79a72ba1af85de35a6ae222f"

SMOKE_C = r"""
#include <stdio.h>
#include <string.h>
#include "ares.h"

int main(void) {
    if (ares_library_init(ARES_LIB_INIT_ALL) != ARES_SUCCESS) {
        fprintf(stderr, "ares_library_init failed\n");
        return 1;
    }

    ares_dns_record_t *rec = NULL;
    if (ares_dns_record_create(&rec, 0x1234, ARES_FLAG_RD,
                               ARES_OPCODE_QUERY, ARES_RCODE_NOERROR) != ARES_SUCCESS) {
        fprintf(stderr, "ares_dns_record_create failed\n");
        return 2;
    }
    if (ares_dns_record_query_add(rec, "example.com", ARES_REC_TYPE_A,
                                  ARES_CLASS_IN) != ARES_SUCCESS) {
        fprintf(stderr, "ares_dns_record_query_add failed\n");
        return 3;
    }

    unsigned char *buf = NULL;
    size_t len = 0;
    if (ares_dns_write(rec, &buf, &len) != ARES_SUCCESS || len == 0) {
        fprintf(stderr, "ares_dns_write failed\n");
        return 4;
    }

    ares_dns_record_t *parsed = NULL;
    if (ares_dns_parse(buf, len, 0, &parsed) != ARES_SUCCESS) {
        fprintf(stderr, "ares_dns_parse failed\n");
        return 5;
    }

    if (ares_dns_record_get_id(parsed) != 0x1234 ||
        ares_dns_record_query_cnt(parsed) != 1) {
        fprintf(stderr, "parsed record mismatch\n");
        return 6;
    }

    const char *qname = NULL;
    ares_dns_rec_type_t qtype = 0;
    ares_dns_class_t qclass = 0;
    if (ares_dns_record_query_get(parsed, 0, &qname, &qtype, &qclass) != ARES_SUCCESS ||
        !qname || strcmp(qname, "example.com") != 0 || qtype != ARES_REC_TYPE_A) {
        fprintf(stderr, "query_get mismatch\n");
        return 7;
    }

    ares_dns_record_destroy(parsed);
    ares_free_string(buf);
    ares_dns_record_destroy(rec);
    ares_library_cleanup();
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
        if got != CARES_SHA256:
            raise RuntimeError(f"SHA-256 mismatch for {explicit}: {got} != {CARES_SHA256}")
        return explicit

    cache_dir.mkdir(parents=True, exist_ok=True)
    tarball = cache_dir / f"c-ares-{CARES_VERSION}.tar.gz"
    if tarball.is_file() and sha256_file(tarball) == CARES_SHA256:
        return tarball

    urllib.request.urlretrieve(CARES_URL, tarball)
    got = sha256_file(tarball)
    if got != CARES_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(f"Downloaded SHA-256 mismatch: {got} != {CARES_SHA256}")
    return tarball


def run(cmd: list[str], cwd: Path) -> None:
    proc = subprocess.run(cmd, cwd=str(cwd), capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(
            f"Command failed ({proc.returncode}): {' '.join(cmd)}\n"
            f"STDOUT:\n{proc.stdout[-2000:]}\nSTDERR:\n{proc.stderr[-2000:]}"
        )


def test_opt_level(tarball: Path, opt: int) -> None:
    with tempfile.TemporaryDirectory(prefix=f"cares_o{opt}_") as tmp:
        tmp_path = Path(tmp)
        run(["tar", "-xzf", str(tarball), "-C", str(tmp_path)], cwd=tmp_path)
        src_dir = tmp_path / f"c-ares-{CARES_VERSION}"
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
                "-DCARES_STATIC=ON",
                "-DCARES_SHARED=OFF",
                "-DCARES_BUILD_TESTS=OFF",
                "-DCARES_BUILD_TOOLS=OFF",
            ],
            cwd=tmp_path,
        )
        run(["cmake", "--build", str(bld_dir), "-j4"], cwd=tmp_path)

        smoke_c = tmp_path / "smoke.c"
        smoke_bin = tmp_path / "smoke"
        smoke_c.write_text(SMOKE_C)

        inc_dir = src_dir / "include"
        bld_inc = bld_dir / "include"
        lib_a = bld_dir / "lib" / "libcares.a"
        run(
            [
                str(ZEROCC),
                "--bundled-sysroot",
                f"-O{opt}",
                f"-I{inc_dir}",
                f"-I{bld_inc}",
                str(smoke_c),
                str(lib_a),
                "-lpthread",
                "-o",
                str(smoke_bin),
            ],
            cwd=tmp_path,
        )
        run([str(smoke_bin)], cwd=tmp_path)
        print(f"[PASS] c-ares {CARES_VERSION} x86-64 -O{opt} (build + DNS write/parse)")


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
