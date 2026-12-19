#!/usr/bin/env python3
"""Pinned libffi 3.4.6 x86-64 O0/O2/O3 build + call/variadic/struct/closure smoke gate."""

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
LIBFFI_VERSION = "3.4.6"
LIBFFI_URL = (
    "https://github.com/libffi/libffi/releases/download/v3.4.6/"
    "libffi-3.4.6.tar.gz"
)
LIBFFI_SHA256 = (
    "b0dea9df23c863a7a50e825440f3ebffabd65df1497108e5d437747843895a4e"
)

LIBFFI_C_SRCS = [
    "src/prep_cif.c",
    "src/types.c",
    "src/raw_api.c",
    "src/java_raw_api.c",
    "src/closures.c",
    "src/tramp.c",
    "src/x86/ffi64.c",
    "src/x86/ffiw64.c",
]

SMOKE_HARNESS_C = r"""
#include <ffi.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int32_t a; int32_t b; } Pair8;
typedef struct { int64_t i; double d; } Mixed16;
typedef struct { int64_t a; int64_t b; double c; } Big24;

static int64_t fn_mixed_spill(
    int8_t i1, uint16_t i2, int32_t i3, uint32_t i4,
    int64_t i5, uint64_t i6, int32_t i7, int64_t i8,
    float f1, double f2, float f3, double f4,
    float f5, double f6, float f7, double f8,
    double f9, float f10, const char *tag) {
    double sum = (double)i1 + (double)i2 + (double)i3 + (double)i4 +
                 (double)i5 + (double)i6 + (double)i7 + (double)i8 +
                 (double)f1 + f2 + (double)f3 + f4 +
                 (double)f5 + f6 + (double)f7 + f8 + f9 + (double)f10;
    return (int64_t)sum + (int64_t)strlen(tag);
}

static int fn_variadic(int count, ...) {
    va_list ap;
    va_start(ap, count);
    int acc = 0;
    for (int i = 0; i < count; i++) {
        if (i % 2 == 0) acc += va_arg(ap, int);
        else acc += (int)va_arg(ap, double);
    }
    va_end(ap);
    return acc;
}

static Pair8 fn_pair8(Pair8 p) {
    Pair8 r = { p.a + 10, p.b * 3 };
    return r;
}

static Mixed16 fn_mixed16(Mixed16 m) {
    Mixed16 r = { m.i + 7, m.d * 2.5 };
    return r;
}

static Big24 fn_big24(Big24 x, int64_t scale) {
    Big24 r = { x.a * scale, x.b + scale, x.c + (double)scale };
    return r;
}

static void closure_target(ffi_cif *cif, void *ret, void **args, void *userdata) {
    (void)cif;
    int64_t bias = *(int64_t *)userdata;
    int32_t a = *(int32_t *)args[0];
    double b = *(double *)args[1];
    Pair8 p = *(Pair8 *)args[2];
    *(int64_t *)ret = bias + (int64_t)a + (int64_t)b + (int64_t)p.a + (int64_t)p.b;
}

static int test_basic_and_spill(void) {
    ffi_cif cif;
    ffi_type *arg_types[19] = {
        &ffi_type_sint8, &ffi_type_uint16, &ffi_type_sint32, &ffi_type_uint32,
        &ffi_type_sint64, &ffi_type_uint64, &ffi_type_sint32, &ffi_type_sint64,
        &ffi_type_float, &ffi_type_double, &ffi_type_float, &ffi_type_double,
        &ffi_type_float, &ffi_type_double, &ffi_type_float, &ffi_type_double,
        &ffi_type_double, &ffi_type_float, &ffi_type_pointer
    };
    if (ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 19, &ffi_type_sint64, arg_types) != FFI_OK)
        return 1;
    int8_t i1 = -3; uint16_t i2 = 10; int32_t i3 = 20; uint32_t i4 = 30;
    int64_t i5 = 40; uint64_t i6 = 50; int32_t i7 = 60; int64_t i8 = 70;
    float f1 = 1.0f; double f2 = 2.0; float f3 = 3.0f; double f4 = 4.0;
    float f5 = 5.0f; double f6 = 6.0; float f7 = 7.0f; double f8 = 8.0;
    double f9 = 9.0; float f10 = 10.0f; const char *tag = "libffi";
    void *vals[19] = {
        &i1, &i2, &i3, &i4, &i5, &i6, &i7, &i8,
        &f1, &f2, &f3, &f4, &f5, &f6, &f7, &f8,
        &f9, &f10, &tag
    };
    int64_t ret = 0;
    ffi_call(&cif, FFI_FN(fn_mixed_spill), &ret, vals);
    int64_t expected = (-3 + 10 + 20 + 30 + 40 + 50 + 60 + 70) +
                       (1 + 2 + 3 + 4 + 5 + 6 + 7 + 8 + 9 + 10) + 6;
    if (ret != expected) {
        fprintf(stderr, "spill mismatch: got %lld, expected %lld\n",
                (long long)ret, (long long)expected);
        return 2;
    }
    return 0;
}

static int test_variadic(void) {
    ffi_cif cif;
    ffi_type *arg_types[5] = {
        &ffi_type_sint32, &ffi_type_sint32, &ffi_type_double,
        &ffi_type_sint32, &ffi_type_double
    };
    if (ffi_prep_cif_var(&cif, FFI_DEFAULT_ABI, 1, 5, &ffi_type_sint32, arg_types) != FFI_OK)
        return 3;
    int count = 4, a0 = 11, a2 = 22;
    double a1 = 3.5, a3 = 4.5;
    void *vals[5] = { &count, &a0, &a1, &a2, &a3 };
    int ret = 0;
    ffi_call(&cif, FFI_FN(fn_variadic), &ret, vals);
    if (ret != 11 + 3 + 22 + 4) {
        fprintf(stderr, "variadic mismatch: got %d\n", ret);
        return 4;
    }
    return 0;
}

static int test_structs(void) {
    ffi_type *p8_elems[3] = { &ffi_type_sint32, &ffi_type_sint32, NULL };
    ffi_type t_pair8 = { 0, 0, FFI_TYPE_STRUCT, p8_elems };
    ffi_cif cif8;
    ffi_type *a8[1] = { &t_pair8 };
    if (ffi_prep_cif(&cif8, FFI_DEFAULT_ABI, 1, &t_pair8, a8) != FFI_OK) return 5;
    Pair8 p_in = { 5, 7 }, p_out = { 0, 0 };
    void *v8[1] = { &p_in };
    ffi_call(&cif8, FFI_FN(fn_pair8), &p_out, v8);
    if (p_out.a != 15 || p_out.b != 21) return 6;

    ffi_type *m16_elems[3] = { &ffi_type_sint64, &ffi_type_double, NULL };
    ffi_type t_mixed16 = { 0, 0, FFI_TYPE_STRUCT, m16_elems };
    ffi_cif cif16;
    ffi_type *a16[1] = { &t_mixed16 };
    if (ffi_prep_cif(&cif16, FFI_DEFAULT_ABI, 1, &t_mixed16, a16) != FFI_OK) return 7;
    Mixed16 m_in = { 100, 1.5 }, m_out = { 0, 0.0 };
    void *v16[1] = { &m_in };
    ffi_call(&cif16, FFI_FN(fn_mixed16), &m_out, v16);
    if (m_out.i != 107 || fabs(m_out.d - 3.75) > 1e-12) return 8;

    ffi_type *b24_elems[4] = {
        &ffi_type_sint64, &ffi_type_sint64, &ffi_type_double, NULL
    };
    ffi_type t_big24 = { 0, 0, FFI_TYPE_STRUCT, b24_elems };
    ffi_cif cif24;
    ffi_type *a24[2] = { &t_big24, &ffi_type_sint64 };
    if (ffi_prep_cif(&cif24, FFI_DEFAULT_ABI, 2, &t_big24, a24) != FFI_OK) return 9;
    Big24 b_in = { 3, 4, 5.5 }, b_out = { 0, 0, 0.0 };
    int64_t scale = 9;
    void *v24[2] = { &b_in, &scale };
    ffi_call(&cif24, FFI_FN(fn_big24), &b_out, v24);
    if (b_out.a != 27 || b_out.b != 13 || fabs(b_out.c - 14.5) > 1e-12) return 10;
    return 0;
}

static int test_closure(void) {
    ffi_type *p8_elems[3] = { &ffi_type_sint32, &ffi_type_sint32, NULL };
    ffi_type t_pair8 = { 0, 0, FFI_TYPE_STRUCT, p8_elems };
    ffi_type *c_args[3] = { &ffi_type_sint32, &ffi_type_double, &t_pair8 };
    ffi_cif cif;
    if (ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 3, &ffi_type_sint64, c_args) != FFI_OK)
        return 11;
    void *code = NULL;
    ffi_closure *closure = ffi_closure_alloc(sizeof(ffi_closure), &code);
    if (!closure || !code) return 12;
    int64_t bias = 1000;
    if (ffi_prep_closure_loc(closure, &cif, closure_target, &bias, code) != FFI_OK)
        return 13;
    typedef int64_t (*clos_fn)(int32_t, double, Pair8);
    clos_fn fn = (clos_fn)code;
    Pair8 p = { 12, 34 };
    int64_t res = fn(5, 6.25, p);
    ffi_closure_free(closure);
    if (res != 1000 + 5 + 6 + 12 + 34) {
        fprintf(stderr, "closure mismatch: got %lld\n", (long long)res);
        return 14;
    }
    return 0;
}

int main(void) {
    int rc;
    if ((rc = test_basic_and_spill()) != 0) return rc;
    if ((rc = test_variadic()) != 0) return rc;
    if ((rc = test_structs()) != 0) return rc;
    if ((rc = test_closure()) != 0) return rc;
    printf("libffi_smoke ok\n");
    return 0;
}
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
    tarball = cache_dir / f"libffi-{LIBFFI_VERSION}.tar.gz"
    if tarball.exists() and sha256_file(tarball) == LIBFFI_SHA256:
        return tarball
    print(f"Downloading libffi {LIBFFI_VERSION} from {LIBFFI_URL} ...")
    urllib.request.urlretrieve(LIBFFI_URL, tarball)
    actual = sha256_file(tarball)
    if actual != LIBFFI_SHA256:
        tarball.unlink(missing_ok=True)
        raise RuntimeError(
            f"SHA-256 mismatch for {tarball}: got {actual}, expected {LIBFFI_SHA256}"
        )
    return tarball


def run_level(
    zerocc: Path,
    tarball: Path | None,
    src_dir_in: Path | None,
    workdir: Path,
    level: int,
) -> None:
    lvl_dir = workdir / f"O{level}"
    lvl_dir.mkdir(parents=True, exist_ok=True)
    if src_dir_in is not None:
        src = lvl_dir / "src"
        shutil.copytree(src_dir_in, src)
    else:
        assert tarball is not None
        with tarfile.open(tarball, "r:gz") as tf:
            tf.extractall(lvl_dir)
        src = lvl_dir / f"libffi-{LIBFFI_VERSION}"

    subprocess.run(
        ["./configure", "--disable-shared", "--enable-static", "--disable-docs"],
        cwd=src,
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )

    cfg_dir = src / "x86_64-pc-linux-gnu"
    inc_flags = [
        f"-I{cfg_dir}",
        f"-I{cfg_dir / 'include'}",
        f"-I{src}",
        f"-I{src / 'include'}",
        f"-I{src / 'src' / 'x86'}",
    ]
    cflags = inc_flags + [
        "-DFFI_BUILDING",
        "-D_GNU_SOURCE",
        "-DMFD_CLOEXEC=1U",
        "-DMAP_FIXED=0x10",
        f"-O{level}",
    ]

    obj_dir = lvl_dir / "obj"
    obj_dir.mkdir(parents=True, exist_ok=True)
    objs: list[Path] = []
    for rel in LIBFFI_C_SRCS:
        obj = obj_dir / (Path(rel).stem + ".o")
        subprocess.run(
            [str(zerocc), *cflags, "-c", str(src / rel), "-o", str(obj)],
            check=True,
        )
        objs.append(obj)

    for asm_rel in ("src/x86/unix64.S", "src/x86/win64.S"):
        asm_obj = obj_dir / (Path(asm_rel).stem + ".o")
        subprocess.run(
            ["gcc", *cflags, "-fcf-protection=none", "-c", str(src / asm_rel), "-o", str(asm_obj)],
            check=True,
        )
        objs.append(asm_obj)

    libffi_a = lvl_dir / "libffi.a"
    subprocess.run(["ar", "rcs", str(libffi_a), *[str(o) for o in objs]], check=True)

    harness_c = lvl_dir / "smoke.c"
    harness_c.write_text(SMOKE_HARNESS_C, encoding="utf-8")
    harness_bin = lvl_dir / "smoke"
    subprocess.run(
        [str(zerocc), *inc_flags, f"-O{level}", str(harness_c), str(libffi_a), "-lm", "-o", str(harness_bin)],
        check=True,
    )
    res = subprocess.run([str(harness_bin)], check=True, capture_output=True, text=True)
    if "libffi_smoke ok" not in res.stdout:
        raise RuntimeError(f"O{level} unexpected stdout: {res.stdout!r}")
    print(f"[PASS] libffi {LIBFFI_VERSION} x86-64 -O{level} (build + call/variadic/struct/closure)")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--levels",
        nargs="+",
        type=int,
        default=[0, 2, 3],
        help="Optimization levels to test (default: 0 2 3)",
    )
    parser.add_argument(
        "--src-dir",
        type=Path,
        default=None,
        help="Optional pre-extracted libffi source directory",
    )
    parser.add_argument(
        "--cache-dir",
        type=Path,
        default=Path("/tmp/zerocc_tarball_cache"),
        help="Tarball cache directory",
    )
    args = parser.parse_args()

    zerocc = ROOT / "build" / "bin" / "zerocc"
    if not zerocc.exists():
        print(f"error: {zerocc} not found; build it first", file=sys.stderr)
        return 1

    tarball = None if args.src_dir else ensure_tarball(args.cache_dir)
    with tempfile.TemporaryDirectory(prefix="zerocc_libffi_") as td:
        workdir = Path(td)
        for lvl in args.levels:
            run_level(zerocc, tarball, args.src_dir, workdir, lvl)
    return 0


if __name__ == "__main__":
    sys.exit(main())
