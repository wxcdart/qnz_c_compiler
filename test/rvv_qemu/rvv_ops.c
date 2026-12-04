#include <riscv_vector.h>
#include <stdio.h>
#include <stdint.h>
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static int fails;
static int32_t sum_i32(const int32_t *a, size_t n) {
    int32_t s = 0;
    for (size_t vl; n > 0; n -= vl, a += vl) {
        vl = __riscv_vsetvl_e32m1(n);
        vint32m1_t x = __riscv_vle32_v_i32m1(a, vl);
        vint32m1_t z = __riscv_vmv_v_x_i32m1(0, vl);
        s += __riscv_vmv_x_s_i32m1_i32(__riscv_vredsum_vs_i32m1_i32m1(x, z, vl));
    }
    return s;
}
static void vmuladd_f32(float *o, const float *a, const float *b, size_t n) {
    for (size_t vl; n > 0; n -= vl, a += vl, b += vl, o += vl) {
        vl = __riscv_vsetvl_e32m1(n);
        vfloat32m1_t x = __riscv_vle32_v_f32m1(a, vl);
        vfloat32m1_t y = __riscv_vle32_v_f32m1(b, vl);
        __riscv_vse32_v_f32m1(o, __riscv_vfadd_vv_f32m1(x, y, vl), vl);
    }
}
static void vadd_f64(double *o, const double *a, const double *b, size_t n) {
    for (size_t vl; n > 0; n -= vl, a += vl, b += vl, o += vl) {
        vl = __riscv_vsetvl_e64m1(n);
        __riscv_vse64_v_f64m1(o, __riscv_vfadd_vv_f64m1(__riscv_vle64_v_f64m1(a, vl), __riscv_vle64_v_f64m1(b, vl), vl), vl);
    }
}
static void strided(int32_t *o, const int32_t *a, ptrdiff_t strideb, size_t n) {
    for (size_t vl; n > 0; n -= vl, a += vl * (strideb / 4), o += vl) {
        vl = __riscv_vsetvl_e32m1(n);
        __riscv_vse32_v_i32m1(o, __riscv_vlse32_v_i32m1(a, strideb, vl), vl);
    }
}
static void copy_i8(int8_t *o, const int8_t *a, size_t n) {
    for (size_t vl; n > 0; n -= vl, a += vl, o += vl) {
        vl = __riscv_vsetvl_e8m1(n);
        __riscv_vse8_v_i8m1(o, __riscv_vle8_v_i8m1(a, vl), vl);
    }
}
int main(void) {
    int32_t a[50]; for (int i = 0; i < 50; i++) a[i] = i + 1;
    CHECK(sum_i32(a, 50) == 1275);
    CHECK(sum_i32(a, 3) == 6);
    float fa[23], fb[23], fo[26]; for (int i = 0; i < 23; i++) { fa[i] = i; fb[i] = 0.5f * i; } for (int i = 0; i < 26; i++) fo[i] = -1;
    vmuladd_f32(fo, fa, fb, 23);
    for (int i = 0; i < 23; i++) CHECK(fo[i] == 1.5f * i);
    CHECK(fo[23] == -1);
    double da[11], db[11], dout[11]; for (int i = 0; i < 11; i++) { da[i] = i; db[i] = 2.0 * i; }
    vadd_f64(dout, da, db, 11);
    for (int i = 0; i < 11; i++) CHECK(dout[i] == 3.0 * i);
    int32_t so[10]; strided(so, a, 8, 10);
    for (int i = 0; i < 10; i++) CHECK(so[i] == a[2 * i]);
    int8_t ia[37], ib[37], io[40]; for (int i = 0; i < 37; i++) { ia[i] = i; ib[i] = 3; } for (int i = 0; i < 40; i++) io[i] = 99;
    copy_i8(io, ia, 37);
    for (int i = 0; i < 37; i++) CHECK(io[i] == i);
    CHECK(io[37] == 99);
    return fails ? 1 : 0;
}
