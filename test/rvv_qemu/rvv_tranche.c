/* Sprint 582: RVV LMUL groups, fractional LMUL, masking, widening/narrowing. */
#include <riscv_vector.h>
#include <stdio.h>
#include <stdint.h>
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static int fails;
int main(void) {
    /* vsetvl LMUL scaling (128-bit slot model: m1 e32 = 4 lanes) */
    CHECK(__riscv_vsetvlmax_e32m2() == 8);
    CHECK(__riscv_vsetvlmax_e32m4() == 16);
    CHECK(__riscv_vsetvlmax_e32m8() == 32);
    CHECK(__riscv_vsetvlmax_e32mf2() == 2);
    CHECK(__riscv_vsetvlmax_e8mf8() == 2);
    CHECK(__riscv_vsetvl_e32m2(5) == 5);
    CHECK(__riscv_vsetvl_e32m2(100) == 8);
    CHECK(sizeof(vint32m2_t) == 32);
    CHECK(sizeof(vint32m8_t) == 128);
    CHECK(sizeof(vint32mf2_t) == 8);

    /* m2 strip-mined add */
    {
        int32_t a[37], b[37], o[40];
        for (int i = 0; i < 37; i++) { a[i] = i; b[i] = 100 - i; }
        for (int i = 0; i < 40; i++) o[i] = -1;
        int32_t *pa = a, *pb = b, *po = o;
        for (size_t n = 37, vl; n > 0; n -= vl, pa += vl, pb += vl, po += vl) {
            vl = __riscv_vsetvl_e32m2(n);
            __riscv_vse32_v_i32m2(po, __riscv_vadd_vv_i32m2(
                __riscv_vle32_v_i32m2(pa, vl), __riscv_vle32_v_i32m2(pb, vl), vl), vl);
        }
        for (int i = 0; i < 37; i++) CHECK(o[i] == 100);
    }
    /* m4 mul, m8 sub, mf2 add */
    {
        int16_t a[16], b[16], o[16];
        for (int i = 0; i < 16; i++) { a[i] = i + 1; b[i] = 2; }
        size_t vl = __riscv_vsetvlmax_e16m4();
        __riscv_vse16_v_i16m4(o, __riscv_vmul_vv_i16m4(
            __riscv_vle16_v_i16m4(a, vl), __riscv_vle16_v_i16m4(b, vl), vl), vl);
        for (int i = 0; i < 16; i++) CHECK(o[i] == 2 * (i + 1));
        int8_t c[128], d[128], e[128];
        for (int i = 0; i < 128; i++) { c[i] = 100; d[i] = i; }
        vl = __riscv_vsetvlmax_e8m8();
        __riscv_vse8_v_i8m8(e, __riscv_vsub_vv_i8m8(
            __riscv_vle8_v_i8m8(c, vl), __riscv_vle8_v_i8m8(d, vl), vl), vl);
        for (int i = 0; i < 128; i++) CHECK(e[i] == (int8_t)(100 - i));
        int32_t f[2] = {5, 7}, g[2] = {1, 2}, h[2];
        vl = __riscv_vsetvlmax_e32mf2();
        __riscv_vse32_v_i32mf2(h, __riscv_vadd_vv_i32mf2(
            __riscv_vle32_v_i32mf2(f, vl), __riscv_vle32_v_i32mf2(g, vl), vl), vl);
        CHECK(h[0] == 6 && h[1] == 9);
        float fa[8], fb[8], fo[8];
        for (int i = 0; i < 8; i++) { fa[i] = i; fb[i] = 0.5f; }
        vl = __riscv_vsetvlmax_e32m2();
        __riscv_vse32_v_f32m2(fo, __riscv_vfmul_vv_f32m2(
            __riscv_vle32_v_f32m2(fa, vl), __riscv_vle32_v_f32m2(fb, vl), vl), vl);
        for (int i = 0; i < 8; i++) CHECK(fo[i] == 0.5f * i);
    }
    /* get/set subvector */
    {
        int32_t a[8], o[8];
        for (int i = 0; i < 8; i++) a[i] = i;
        size_t vl = __riscv_vsetvlmax_e32m2();
        vint32m2_t v = __riscv_vle32_v_i32m2(a, vl);
        vint32m1_t hi = __riscv_vget_v_i32m2_i32m1(v, 1);
        int32_t tmp[4];
        __riscv_vse32_v_i32m1(tmp, hi, 4);
        CHECK(tmp[0] == 4 && tmp[3] == 7);
        vint32m2_t w = __riscv_vset_v_i32m1_i32m2(v, 0, hi);
        __riscv_vse32_v_i32m2(o, w, vl);
        CHECK(o[0] == 4 && o[3] == 7 && o[4] == 4 && o[7] == 7);
    }
    /* masking: compare -> vmerge, masked add _m/_mu, masked load/store */
    {
        int32_t a[4] = {1, 5, 3, 8}, b[4] = {2, 2, 2, 2}, o[4];
        size_t vl = __riscv_vsetvlmax_e32m1();
        vint32m1_t va = __riscv_vle32_v_i32m1(a, vl);
        vint32m1_t vb = __riscv_vle32_v_i32m1(b, vl);
        vbool32_t lt = __riscv_vmslt_vv_i32m1_b32(vb, va, vl); /* a > 2 */
        __riscv_vse32_v_i32m1(o, __riscv_vmerge_vvm_i32m1(vb, va, lt, vl), vl);
        CHECK(o[0] == 2 && o[1] == 5 && o[2] == 3 && o[3] == 8);
        __riscv_vse32_v_i32m1(o, __riscv_vadd_vv_i32m1_m(lt, va, vb, vl), vl);
        CHECK(o[0] == 0 && o[1] == 7 && o[2] == 5 && o[3] == 10);
        __riscv_vse32_v_i32m1(o, __riscv_vadd_vv_i32m1_mu(vb, lt, va, vb, vl), vl);
        CHECK(o[0] == 2 && o[1] == 7 && o[2] == 5 && o[3] == 10);
        int32_t src[4] = {10, 20, 30, 40};
        __riscv_vse32_v_i32m1(o, __riscv_vle32_v_i32m1_m(lt, src, vl), vl);
        CHECK(o[0] == 0 && o[1] == 20 && o[2] == 30 && o[3] == 40);
        __riscv_vse32_v_i32m1(o, __riscv_vle32_v_i32m1_mu(vb, lt, src, vl), vl);
        CHECK(o[0] == 2 && o[1] == 20 && o[2] == 30 && o[3] == 40);
        int32_t dst[4] = {-1, -1, -1, -1};
        __riscv_vse32_v_i32m1_m(lt, dst, va, vl);
        CHECK(dst[0] == -1 && dst[1] == 5 && dst[2] == 3 && dst[3] == 8);
    }
    /* widening */
    {
        int8_t a[16], b[16];
        for (int i = 0; i < 16; i++) { a[i] = (int8_t)(i - 8); b[i] = 3; }
        int16_t o[16];
        size_t vl = __riscv_vsetvlmax_e8m1();
        __riscv_vse16_v_i16m2(o, __riscv_vwmul_vv_i16m2(
            __riscv_vle8_v_i8m1(a, vl), __riscv_vle8_v_i8m1(b, vl), vl), 16);
        for (int i = 0; i < 16; i++) CHECK(o[i] == 3 * (i - 8));
        uint8_t ua[16];
        for (int i = 0; i < 16; i++) ua[i] = 200;
        uint16_t uo[16];
        __riscv_vse16_v_u16m2(uo, __riscv_vwmulu_vv_u16m2(
            __riscv_vle8_v_u8m1(ua, vl), __riscv_vle8_v_u8m1(ua, vl), vl), 16);
        for (int i = 0; i < 16; i++) CHECK(uo[i] == 40000);
        int32_t x[4] = {100000, -100000, 7, -7}, y[4] = {100000, 100000, 3, 3};
        int64_t zo[4];
        vl = __riscv_vsetvlmax_e32m1();
        __riscv_vse64_v_i64m2(zo, __riscv_vwadd_vv_i64m2(
            __riscv_vle32_v_i32m1(x, vl), __riscv_vle32_v_i32m1(y, vl), vl), 4);
        CHECK(zo[0] == 200000 && zo[1] == 0 && zo[2] == 10 && zo[3] == -4);
        float fa[4] = {1.5f, -2.5f, 3.0f, 4.0f}, fb[4] = {2.0f, 2.0f, 0.5f, 0.25f};
        double fo[4];
        __riscv_vse64_v_f64m2(fo, __riscv_vfwmul_vv_f64m2(
            __riscv_vle32_v_f32m1(fa, vl), __riscv_vle32_v_f32m1(fb, vl), vl), 4);
        CHECK(fo[0] == 3.0 && fo[1] == -5.0 && fo[2] == 1.5 && fo[3] == 1.0);
    }
    /* narrowing */
    {
        int32_t a[8] = {256, -256, 1000, -1000, 32767 * 2, -32768 * 2, 5, -5};
        int16_t o[8];
        size_t vl = __riscv_vsetvlmax_e32m2();
        __riscv_vse16_v_i16m1(o, __riscv_vnsra_wx_i16m1(
            __riscv_vle32_v_i32m2(a, vl), 1, 8), 8);
        CHECK(o[0] == 128 && o[1] == -128 && o[2] == 500 && o[3] == -500);
        CHECK(o[4] == 32767 && o[5] == -32768 && o[6] == 2 && o[7] == -3);
        __riscv_vse16_v_i16m1(o, __riscv_vnclip_wx_i16m1(
            __riscv_vle32_v_i32m2(a, vl), 1, 8), 8);
        CHECK(o[0] == 128 && o[1] == -128 && o[2] == 500 && o[6] == 3 && o[7] == -2);
        int32_t big[8] = {1000000, -1000000, 0, 0, 0, 0, 0, 0};
        __riscv_vse16_v_i16m1(o, __riscv_vnclip_wx_i16m1(
            __riscv_vle32_v_i32m2(big, vl), 1, 8), 8);
        CHECK(o[0] == 32767 && o[1] == -32768);
        uint16_t uo[8];
        __riscv_vse16_v_u16m1(uo, __riscv_vnclipu_wx_u16m1(
            __riscv_vle32_v_i32m2(big, vl), 1, 8), 8);
        CHECK(uo[0] == 65535 && uo[1] == 0);
        uint8_t sh[16];
        for (int i = 0; i < 16; i++) sh[i] = 2;
        __riscv_vse16_v_i16m1(o, __riscv_vnsra_wv_i16m1(
            __riscv_vle32_v_i32m2(a, vl), __riscv_vle8_v_u8m1(sh, 16), 8), 8);
        CHECK(o[0] == 64 && o[1] == -64 && o[2] == 250);
    }
    if (fails) printf("%d fails\n", fails);
    return fails ? 1 : 0;
}
