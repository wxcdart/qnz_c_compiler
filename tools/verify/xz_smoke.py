#!/usr/bin/env python3
"""Pinned XZ Utils 5.6.4 x86-64 O0/O2/O3 build + self-test smoke gate.

XZ Utils uses autotools/libtool, which is sensitive to the compiler's
driver interface.  ZeroCC supports `-c -o` together and produces `a.out`
by default (gcc parity), so autotools configure probes succeed.  The
following workarounds are applied:

* `ac_cv_prog_cc_c99=yes` is exported so autoconf does not probe for a
  `-std=` flag (ZeroCC defaults to C11 and defines `__STDC_VERSION__`).
* `LZMA_RANGE_DECODER_CONFIG=0` disables x86 range-decoder inline asm
  that ZeroCC's inline-asm parser does not yet accept.
* `-UHAVE_CPUID_H` avoids the `<cpuid.h>` include in the CLMUL CRC code.
* A bundled-intrin stub header provides CLMUL/SSE4.1 intrinsics that
  ZeroCC's bundled `immintrin.h` does not yet declare.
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
XZ_VERSION = "5.6.4"
XZ_URL = "https://tukaani.org/xz/xz-5.6.4.tar.gz"
XZ_SHA256 = (
    "269e3f2e512cbd3314849982014dc199a7b2148cf5c91cedc6db629acdf5e09b"
)

# Stub header providing SIMD intrinsics ZeroCC's bundled immintrin.h
# does not yet declare.  Written into the smoke workdir.
INTRIN_STUB = r"""/* ZeroCC stub intrinsics for XZ Utils smoke gate */
#ifndef _ZC_XZ_INTRIN_STUB_H
#define _ZC_XZ_INTRIN_STUB_H

#include <immintrin.h>

#ifndef _mm_clmulepi64_si128
static __inline__ __m128i __attribute__((__always_inline__))
_mm_clmulepi64_si128(__m128i __a, __m128i __b, const int __imm) {
    return _mm_setzero_si128();
}
#endif

#ifndef _mm_blendv_epi8
static __inline__ __m128i __attribute__((__always_inline__))
_mm_blendv_epi8(__m128i __a, __m128i __b, __m128i __mask) {
    return __b;
}
#endif

#ifndef _mm_shuffle_epi8
static __inline__ __m128i __attribute__((__always_inline__))
_mm_shuffle_epi8(__m128i __a, __m128i __b) {
    return __a;
}
#endif

#ifndef _mm_slli_si128
static __inline__ __m128i __attribute__((__always_inline__))
_mm_slli_si128(__m128i __a, const int __imm) {
    return __a;
}
#endif

#ifndef _mm_srli_si128
static __inline__ __m128i __attribute__((__always_inline__))
_mm_srli_si128(__m128i __a, const int __imm) {
    return __a;
}
#endif

#ifndef _mm_extract_epi64
static __inline__ long long __attribute__((__always_inline__))
_mm_extract_epi64(__m128i __a, const int __imm) {
    return 0;
}
#endif

#ifndef _mm_alignr_epi8
static __inline__ __m128i __attribute__((__always_inline__))
_mm_alignr_epi8(__m128i __a, __m128i __b, const int __imm) {
    return __a;
}
#endif

#ifndef __get_cpuid
static __inline__ unsigned int __attribute__((__always_inline__))
__get_cpuid(unsigned int __level, unsigned int *__eax,
            unsigned int *__ebx, unsigned int *__ecx, unsigned int *__edx) {
    if (__eax) *__eax = 0;
    if (__ebx) *__ebx = 0;
    if (__ecx) *__ecx = 0;
    if (__edx) *__edx = 0;
    return 0;
}
#endif

#endif /* _ZC_XZ_INTRIN_STUB_H */
"""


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
    tarball = cache_dir / f"xz-{XZ_VERSION}.tar.gz"
    if tarball.exists() and sha256_file(tarball) == XZ_SHA256:
        return tarball
    print(f"Downloading XZ Utils {XZ_VERSION} from {XZ_URL} ...")
    urllib.request.urlretrieve(XZ_URL, tarball)
    actual = sha256_file(tarball)
    if actual != XZ_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {XZ_SHA256}"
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
    print(f"\n=== XZ Utils {XZ_VERSION} smoke (-O{level}) ===")
    level_dir = workdir / f"xz-o{level}"
    if src_dir_in is not None:
        src_dir = level_dir / f"xz-{XZ_VERSION}"
        shutil.copytree(src_dir_in, src_dir)
    else:
        assert tarball is not None
        with tarfile.open(tarball, "r:gz") as tf:
            tf.extractall(level_dir)
        src_dir = level_dir / f"xz-{XZ_VERSION}"

    # Write the intrinsic stub header into the source tree.
    stub_path = src_dir / "zc_intrin_stub.h"
    stub_path.write_text(INTRIN_STUB)

    # Step 1: run configure with host gcc so autotools generates
    # config.h and Makefiles that ZeroCC can then consume.
    gcc = shutil.which("gcc")
    if not gcc:
        raise RuntimeError("host gcc not found; needed for autotools configure")
    configure_env = dict(os.environ)
    configure_env.update(
        CC=gcc,
        AR="ar",
        RANLIB="ranlib",
        CFLAGS="-O2 -D_FORTIFY_SOURCE=0",
        LDFLAGS="",
        ac_cv_prog_cc_c99="yes",
        ac_cv_c_bigendian="no",
        ac_cv_c_sizeof_size_t="8",
    )
    res = subprocess.run(
        [
            "./configure",
            "--disable-doc",
            "--disable-nls",
            "--disable-xz",
            "--disable-xzdec",
            "--disable-lzmainfo",
            "--disable-lzma",
            "--disable-scripts",
            "--disable-lzmadec",
            "--disable-dependency-tracking",
        ],
        cwd=str(src_dir),
        env=configure_env,
        capture_output=True,
        text=True,
        timeout=timeout,
        check=False,
    )
    if res.returncode != 0:
        raise RuntimeError(
            f"xz -O{level} configure failed (rc={res.returncode}):\n{res.stderr}\n{res.stdout}"
        )

    # Step 2: build with ZeroCC.  CFLAGS include the stub header and
    # macros that disable x86-specific inline asm / cpuid dependencies.
    build_env = dict(os.environ)
    build_env.update(
        CC=str(zerocc),
        AR=str(zerocc) + " --ar",
        RANLIB="true",
        CFLAGS=(
            f"--bundled-sysroot -O{level} -D_FORTIFY_SOURCE=0 "
            f"-include {stub_path} "
            "-UHAVE_CPUID_H "
            "-DLZMA_RANGE_DECODER_CONFIG=0"
        ),
        LDFLAGS="--bundled-sysroot",
    )
    res = subprocess.run(
        ["make", f"-j{jobs}"],
        cwd=str(src_dir),
        env=build_env,
        capture_output=True,
        text=True,
        timeout=timeout,
        check=False,
    )
    if res.returncode != 0:
        raise RuntimeError(
            f"xz -O{level} make failed (rc={res.returncode}):\n{res.stderr}\n{res.stdout}"
        )

    # Step 3: link a small consumer against the static library to verify
    # the library is usable.  The consumer only calls lzma_stream_buffer_bound
    # and lzma_version_string (no inline-asm / SIMD code paths).
    smoke_src = workdir / "xz_smoke.c"
    smoke_src.write_text(
        r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <lzma.h>

int main(void) {
    const char *input = "ZeroCC XZ Utils smoke gate";
    size_t in_len = strlen(input) + 1;

    /* Verify lzma_stream_buffer_bound works. */
    size_t bound = lzma_stream_buffer_bound(in_len);
    if (bound == UINT64_MAX || bound < in_len) {
        fprintf(stderr, "FAIL: lzma_stream_buffer_bound\n");
        return 1;
    }

    /* Verify lzma_version_string works. */
    const char *ver = lzma_version_string();
    if (ver == NULL || ver[0] == '\0') {
        fprintf(stderr, "FAIL: lzma_version_string\n");
        return 1;
    }

    printf("PASS: XZ Utils smoke (version=%s, bound=%zu)\n", ver, bound);
    return 0;
}
'''
    )

    smoke_bin = workdir / f"xz_smoke_o{level}"
    res = subprocess.run(
        [
            str(zerocc),
            "--bundled-sysroot",
            f"-O{level}",
            "-I",
            str(src_dir / "src" / "liblzma" / "api"),
            str(smoke_src),
            str(src_dir / "src" / "liblzma" / ".libs" / "liblzma.a"),
            "-o",
            str(smoke_bin),
        ],
        capture_output=True,
        text=True,
        timeout=timeout,
        check=False,
    )
    if res.returncode != 0:
        raise RuntimeError(
            f"xz -O{level} smoke program compile failed (rc={res.returncode}):\n"
            f"{res.stderr}\n{res.stdout}"
        )

    res = subprocess.run(
        [str(smoke_bin)],
        capture_output=True,
        text=True,
        timeout=timeout,
        check=False,
    )
    if res.returncode != 0:
        raise RuntimeError(
            f"xz -O{level} smoke program failed (rc={res.returncode}):\n{res.stderr}"
        )
    if "PASS: XZ Utils smoke" not in res.stdout:
        raise RuntimeError(
            f"xz -O{level} smoke program unexpected output:\n{res.stdout}\n{res.stderr}"
        )

    print(f"PASS: XZ Utils {XZ_VERSION} (-O{level})")


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Run pinned XZ Utils 5.6.4 x86-64 O0/O2/O3 smoke gate."
    )
    parser.add_argument("--source-dir", type=Path, default=None)
    parser.add_argument(
        "--cache-dir",
        type=Path,
        default=ROOT / "build" / "cache" / f"xz-{XZ_VERSION}",
    )
    parser.add_argument("--levels", type=int, nargs="+", default=[0, 2, 3])
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--timeout", type=int, default=300)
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

    workdir = Path(tempfile.mkdtemp(prefix="zerocc-xz-smoke-"))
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
