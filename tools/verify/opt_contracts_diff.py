#!/usr/bin/env python3
"""Joint 14: Optimizer Memory/Trap & Strict-FP Contracts differential gate.

Compiles and executes a targeted corpus of optimizer-contract and strict
IEEE-754 floating-point programs under reference gcc (gcc-15/gcc -O2) vs
zerocc at -O0, -O1, -O2, -O3 in both AOT and JIT modes. Fails on any exit
code or stdout divergence.

Usage: python3 tools/verify/opt_contracts_diff.py [--zc build/bin/zerocc]
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))
from tools import find_repo_root

ROOT = find_repo_root()

CASES = {
    "licm_zero_trip_store_null": r"""
#include <stdio.h>
__attribute__((noinline)) static void f(int *p, int n) {
    for (int i = 0; i < n; i++) *p = 99;
}
int main(void) { int x = 5; f(&x, 0); f((int*)0, 0); printf("%d\n", x); return 0; }
""",
    "licm_cond_store_null": r"""
#include <stdio.h>
__attribute__((noinline)) static void f(int *p, int n, int flag) {
    for (int i = 0; i < n; i++) {
        if (flag) *p = 99;
    }
}
int main(void) { int x = 5; f(&x, 4, 0); f((int*)0, 4, 0); printf("%d\n", x); return 0; }
""",
    "licm_zero_trip_div_and_load": r"""
#include <stdio.h>
__attribute__((noinline)) static int f_div(int n, int a, int b) {
    int s = 7; for (int i = 0; i < n; i++) s += a / b; return s;
}
__attribute__((noinline)) static int f_ptr(int n, int *p) {
    int s = 11; for (int i = 0; i < n; i++) s += *p; return s;
}
__attribute__((noinline)) static int f_cond_load(int n, int *p, int flag) {
    int s = 0; for (int i = 0; i < n; i++) s += flag ? *p : 1; return s;
}
int main(void) {
    printf("%d %d %d\n", f_div(0, 10, 0), f_ptr(0, (int*)0), f_cond_load(4, (int*)0, 0));
    return 0;
}
""",
    "licm_alias_global_and_struct": r"""
#include <stdio.h>
static int g = 1;
struct S { int a, b; };
__attribute__((noinline)) static int fg(int *p, int n) {
    int s = 0; for (int i = 0; i < n; i++) { s += g; *p += 2; } return s;
}
__attribute__((noinline)) static int fs(struct S *s, int *p, int n) {
    int sum = 0; for (int i = 0; i < n; i++) { sum += s->a; *p += 3; } return sum;
}
int main(void) {
    int r1 = fg(&g, 5);
    struct S s = {1, 2};
    int r2 = fs(&s, &s.a, 5);
    printf("%d %d %d %d\n", r1, g, r2, s.a);
    return 0;
}
""",
    "vec_fp_strict_associativity_and_negzero": r"""
#include <stdio.h>
#include <stdint.h>
#include <string.h>
static uint32_t bitsf(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static uint64_t bitsd(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
__attribute__((noinline)) static float sumf(const float *a, int n) {
    float s = 0.0f; for (int i = 0; i < n; i++) s += a[i]; return s;
}
__attribute__((noinline)) static float sumf_nz(const float *a, int n) {
    float s = -0.0f; for (int i = 0; i < n; i++) s += a[i]; return s;
}
__attribute__((noinline)) static double sumd_nz(const double *a, int n) {
    double s = -0.0; for (int i = 0; i < n; i++) s += a[i]; return s;
}
int main(void) {
    float af[32], nzf[16]; double nzd[16];
    for (int i = 0; i < 32; i++) af[i] = (i == 0) ? 1e8f : (i == 1) ? -1e8f : 1.0f;
    for (int i = 0; i < 16; i++) { nzf[i] = -0.0f; nzd[i] = -0.0; }
    printf("%08x %08x %016llx\n",
        bitsf(sumf(af, 32)), bitsf(sumf_nz(nzf, 16)),
        (unsigned long long)bitsd(sumd_nz(nzd, 16)));
    return 0;
}
""",
    "fp_scalar_signed_zero_and_sccp": r"""
#include <stdio.h>
#include <stdint.h>
#include <string.h>
static uint64_t bits(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
__attribute__((noinline)) static double add_z(double x) { return x + 0.0; }
__attribute__((noinline)) static double sub_z(double x) { return x - 0.0; }
__attribute__((noinline)) static double mul_z(double x) { return x * 0.0; }
__attribute__((noinline)) static uint64_t eq_z(double x) { return (x == 0.0) ? bits(x) : 1; }
int main(void) {
    volatile double nz = -0.0, pz = 0.0, neg = -5.0;
    printf("%016llx %016llx %016llx %016llx %016llx\n",
        (unsigned long long)bits(add_z(nz)),
        (unsigned long long)bits(sub_z(nz)),
        (unsigned long long)bits(mul_z(neg)),
        (unsigned long long)eq_z(nz),
        (unsigned long long)eq_z(pz));
    return 0;
}
""",
    "fp_nan_branch_inversion": r"""
#include <stdio.h>
__attribute__((noinline)) static int lt_inv(double a, double b) { return !(a < b) ? 10 : 20; }
__attribute__((noinline)) static int le_inv(double a, double b) { return !(a <= b) ? 10 : 20; }
__attribute__((noinline)) static int gt_inv(double a, double b) { return !(a > b) ? 10 : 20; }
__attribute__((noinline)) static int ge_inv(double a, double b) { return !(a >= b) ? 10 : 20; }
__attribute__((noinline)) static int self_eq(double x) { return x == x; }
__attribute__((noinline)) static int self_ne(double x) { return x != x; }
int main(void) {
    volatile double nanv = 0.0 / 0.0;
    double n = nanv, one = 1.0;
    printf("%d %d %d %d %d %d\n",
        lt_inv(n, one), le_inv(n, one), gt_inv(n, one), ge_inv(n, one),
        self_eq(n), self_ne(n));
    return 0;
}
""",
    "dse_escaped_ptr_and_partial_store": r"""
#include <stdio.h>
#include <stdint.h>
static int *gp;
__attribute__((noinline)) static void reg(int *p) { gp = p; }
__attribute__((noinline)) static int obs(void) { return *gp; }
__attribute__((noinline)) static int test_esc(void) {
    int x = 1; reg(&x); x = 2; int a = obs(); x = 3; int b = obs(); return a * 10 + b;
}
__attribute__((noinline)) static uint32_t test_part(void) {
    uint32_t x = 0; *(uint32_t*)&x = 0x11223344u; *(uint16_t*)&x = 0x5566u; return x;
}
int main(void) { printf("%d %08x\n", test_esc(), test_part()); return 0; }
""",
    "alias_overlapping_vec_and_slp": r"""
#include <stdio.h>
__attribute__((noinline)) static void shift_add(int *dst, const int *src, int n) {
    for (int i = 0; i < n; i++) dst[i] = src[i] + 1;
}
__attribute__((noinline)) static void slp_dep(int *a) {
    a[1] = a[0] + 1; a[2] = a[1] + 1; a[3] = a[2] + 1; a[4] = a[3] + 1;
}
int main(void) {
    int a[16]; for (int i = 0; i < 16; i++) a[i] = i;
    shift_add(a + 1, a, 15);
    int b[8] = {10, 0, 0, 0, 0, 0, 0, 0};
    slp_dep(b);
    printf("%d %d %d\n", a[15], b[2], b[4]);
    return 0;
}
""",
    "iv_narrow_wrap_and_int_min_div": r"""
#include <stdio.h>
#include <stdint.h>
#include <limits.h>
__attribute__((noinline)) static int wrap_u8(void) {
    int s = 0; uint8_t i = 250; for (int k = 0; k < 12; k++, i++) s += i; return s;
}
__attribute__((noinline)) static int div_guard(int a, int b) {
    if (b == 0 || (a == INT_MIN && b == -1)) return -999;
    return a / b;
}
int main(void) {
    printf("%d %d %d\n", wrap_u8(), div_guard(INT_MIN, -1), div_guard(INT_MIN, 2));
    return 0;
}
""",
    "vec_unknown_alias_overlap_int_and_fp": r"""
#include <stdio.h>
__attribute__((noinline)) static void scale_i(int *dst, const int *src, int n) {
    for (int i = 0; i < n; i++) dst[i] = src[i] * 2;
}
__attribute__((noinline)) static void add_f(float *dst, const float *a, const float *b, int n) {
    for (int i = 0; i < n; i++) dst[i] = a[i] + b[i];
}
__attribute__((noinline)) static void scale_f16(float *dst, const float *src) {
    for (int i = 0; i < 16; i++) dst[i] = src[i] * 2.0f;
}
__attribute__((noinline)) static void two_st(int *p, int *q, int n) {
    for (int i = 0; i < n; i++) { p[i] = 1; q[i] = 2; }
}
int main(void) {
    int a[20]; for (int i = 0; i < 20; i++) a[i] = 1;
    scale_i(a + 1, a, 16);
    float x[20], y[20]; for (int i = 0; i < 20; i++) { x[i] = 1.0f; y[i] = 1.0f; }
    add_f(x + 1, x, y, 16);
    float z[20]; for (int i = 0; i < 20; i++) z[i] = 1.0f;
    scale_f16(z + 1, z);
    int w[20] = {0};
    two_st(w, w + 1, 16);
    printf("%d %d %.1f %.1f %.1f %d %d\n", a[5], a[16], x[5], x[16], z[16], w[1], w[16]);
    return 0;
}
""",
    "loop_fusion_raw_and_alias_safety": r"""
#include <stdio.h>
__attribute__((noinline)) static void raw_shift(int *a, int *b, int n) {
    for (int i = 0; i < n; i++) a[i] = i + 1;
    for (int i = 0; i < n; i++) b[i] = a[i + 1];
}
__attribute__((noinline)) static void alias_pair(int *a, int *b, int n) {
    for (int i = 0; i < n; i++) a[i] = i * 2 + 1;
    for (int i = 0; i < n; i++) b[i] = a[i] + 10;
}
int main(void) {
    int a[20], b[20]; for (int i = 0; i < 20; i++) { a[i] = 100 + i; b[i] = 0; }
    raw_shift(a, b, 16);
    int u[20] = {0};
    alias_pair(u, u + 1, 16);
    printf("%d %d %d %d %d\n", b[0], b[14], b[15], u[1], u[16]);
    return 0;
}
""",
    "slp_intervening_store_and_gvn_pre_loop_delete": r"""
#include <stdio.h>
#include <stdint.h>
struct Vec4i { int x, y, z, w; };
__attribute__((noinline)) static void slp_byte(struct Vec4i *dst, struct Vec4i *a,
                                               const struct Vec4i *b, unsigned char *p) {
    dst->x = a->x + b->x;
    *p = 0x7f;
    dst->y = a->y + b->y;
    dst->z = a->z + b->z;
    dst->w = a->w + b->w;
}
__attribute__((noinline)) static long pre_merge(long cond, long a, long b) {
    long u = a + 1, v = b + 2, x = 0;
    if (cond) x = u * v; else x = 7;
    long k1 = x + 100, k2 = k1 * 3, y = u * v;
    return k2 * 10 + y;
}
__attribute__((noinline)) static int ldel_multi(int n) {
    for (int i = 0; i < n; i++) if (i == 5) goto hit;
    return 11;
hit:
    return 22;
}
__attribute__((noinline)) static int unsw_zero(int *p, int n) {
    int s = 0;
    for (int i = 0; i < n; i++) s += (*p > 0) ? i : -i;
    return s;
}
int main(void) {
    struct Vec4i a = {1,2,3,4}, b = {10,20,30,40}, d = {0};
    slp_byte(&d, &a, &b, (unsigned char *)&a.z);
    printf("%d %d %d %d | %ld %ld | %d %d | %d\n",
        d.x, d.y, d.z, d.w,
        pre_merge(1, 3, 4), pre_merge(0, 3, 4),
        ldel_multi(3), ldel_multi(10),
        unsw_zero((int *)0, 0));
    return 0;
}
""",
}


def pick_gcc():
    for cand in (os.environ.get("OPT_CONTRACTS_GCC"), "gcc-15", "gcc-14", "gcc"):
        if cand and shutil.which(cand):
            return cand
    return None


def run_cmd(cmd):
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=15)
        return p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired:
        return -99, "", "TIMEOUT"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zc", default=str(ROOT / "build" / "bin" / "zerocc"))
    args = ap.parse_args()
    gcc = pick_gcc()
    if not gcc:
        print("opt_contracts_diff: reference gcc not found", file=sys.stderr)
        return 1

    failures = 0
    with tempfile.TemporaryDirectory() as td:
        for name, src in CASES.items():
            cpath = os.path.join(td, f"{name}.c")
            with open(cpath, "w", encoding="utf-8") as f:
                f.write(src)
            ref_bin = os.path.join(td, f"{name}_gcc")
            rc, _, err = run_cmd([gcc, "-O2", "-std=gnu11", cpath, "-o", ref_bin])
            if rc != 0:
                print(f"FAIL {name}: {gcc} build failed: {err.strip()}")
                failures += 1
                continue
            ref_rc, ref_out, _ = run_cmd([ref_bin])
            case_bad = []
            for opt in ("-O0", "-O1", "-O2", "-O3"):
                zbin = os.path.join(td, f"{name}_{opt}")
                crc, _, cerr = run_cmd([args.zc, opt, cpath, "-o", zbin])
                if crc != 0:
                    case_bad.append(f"AOT {opt} compile rc={crc}: {cerr.strip()[:100]}")
                else:
                    zrc, zout, _ = run_cmd([zbin])
                    if (zrc, zout) != (ref_rc, ref_out):
                        case_bad.append(
                            f"AOT {opt} ref=({ref_rc},{ref_out.strip()!r}) got=({zrc},{zout.strip()!r})"
                        )
                jrc, jout, jerr = run_cmd([args.zc, opt, "--run", cpath])
                if (jrc, jout) != (ref_rc, ref_out):
                    case_bad.append(
                        f"JIT {opt} ref=({ref_rc},{ref_out.strip()!r}) got=({jrc},{jout.strip()!r}) {jerr.strip()[:60]}"
                    )
            if case_bad:
                print(f"FAIL {name}:")
                for b in case_bad:
                    print(f"  {b}")
                failures += 1
            else:
                print(f"ok   {name}")
    print(f"opt_contracts_diff: {len(CASES) - failures}/{len(CASES)} passed, {failures} failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
