/* Sprint 671: leading-dimension row vectorization.
 * Inner loops over a[i][j] / i*LD+j with the row stride LD different
 * from the inner trip stayed scalar: the row base (base + i*row_bytes,
 * or i*ld for a runtime leading dimension) classified as non-affine,
 * so the stride check refused a unit-stride access. A pure expression
 * over invariant operands is now invariant, provided no slot feeding
 * it is written in the inner loop. Row gaps past the inner trip are
 * canaries: flattening across them (collapse) or a chunk computed
 * from a stale row would overwrite them. Same-base shifted row
 * accesses (in-place j+1, row stencil, row-shift copy, flat shift by
 * a runtime ld) keep sequential semantics. The long-accumulator
 * widening reduction over a row stays refused (Sprint 657): totals
 * outside int32 must not wrap mod 2^32.
 * Correctness is the scalar model on every target -O0..-O3. */
#include <stdio.h>
#include <string.h>

static float fa[8][64], fb[8][64], fo[8][64];
static double da[8][64], db[8][64], do_[8][64];
static int ia[8][64], ib[8][64], io[8][64];
static float flat[512];

__attribute__((noinline)) static void rows_f(void) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 32; j++)
            fo[i][j] = fa[i][j] + fb[i][j];
}
__attribute__((noinline)) static void rows_d(void) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 32; j++)
            do_[i][j] = da[i][j] * db[i][j];
}
__attribute__((noinline)) static void rows_i(void) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 32; j++)
            io[i][j] = ia[i][j] + ib[i][j];
}
__attribute__((noinline)) static void rows_ptr(float (*o)[64],
                                                const float (*a)[64],
                                                const float (*b)[64], int n) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < 32; j++)
            o[i][j] = a[i][j] + b[i][j];
}
__attribute__((noinline)) static void rows_flat(float *o, const float *a,
                                                 const float *b, int n, int ld) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < 32; j++)
            o[i * ld + j] = a[i * ld + j] + b[i * ld + j];
}
__attribute__((noinline)) static void rows_rt(float (*o)[64],
                                               const float (*a)[64],
                                               const float (*b)[64],
                                               int n, int m) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < m; j++)
            o[i][j] = a[i][j] + b[i][j];
}
__attribute__((noinline)) static void one_row(int i) {
    for (int j = 0; j < 32; j++)
        fo[i][j] = fa[i][j] + fb[i][j];
}
__attribute__((noinline)) static void rows_tail(void) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 33; j++)
            fo[i][j] = fa[i][j] + fb[i][j];
}
__attribute__((noinline)) static void rows_offset(void) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 32; j++)
            fo[i][j + 4] = fa[i][j + 4] + fb[i][j];
}
/* Local rows kept small: a >=2 KiB local array in a noinline function
 * crashes the riscv64 text (-S) path at -O0 on the parent tree too
 * (pre-existing, separate from Sprint 671). */
__attribute__((noinline)) static void rows_local(void) {
    float a[4][32], b[4][32], o[4][32];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 32; j++) {
            a[i][j] = (float)(i * 100 + j);
            b[i][j] = 1.0f;
            o[i][j] = -7.0f;
        }
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 16; j++)
            o[i][j] = a[i][j] + b[i][j];
    fo[0][0] = o[3][15];
    fo[0][1] = o[3][16];
}
__attribute__((noinline)) static void row_copy(void) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 32; j++)
            fo[i][j] = fa[i][j];
}
__attribute__((noinline)) static void row_scale_inplace(void) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 32; j++)
            fa[i][j] = fa[i][j] * 2.0f;
}
__attribute__((noinline)) static int row_reduce_i(int i) {
    int s = 0;
    for (int j = 0; j < 32; j++)
        s += ia[i][j];
    return s;
}
__attribute__((noinline)) static long row_reduce_long(int i) {
    long s = 0;
    for (int j = 0; j < 32; j++)
        s += ia[i][j];
    return s;
}
__attribute__((noinline)) static int one_row_const(void) {
    for (int j = 0; j < 32; j++)
        io[3][j] = ia[3][j] + ib[3][j];
    return (io[3][31] != -1000328 || io[3][32] != -7) ? 1 : 0;
}
/* Controls: sequential semantics a vector chunk would break. */
__attribute__((noinline)) static void row_changes(void) {
    int i = 0;
    for (int j = 0; j < 32; j++) {
        fo[i][j] = fa[i][j] + fb[i][j];
        i = (i + 1) & 7;
    }
}
__attribute__((noinline)) static void in_place_shift(void) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 32; j++)
            fa[i][j + 1] = fa[i][j] * 2.0f;
}
__attribute__((noinline)) static void row_stencil(void) {
    for (int i = 1; i < 8; i++)
        for (int j = 0; j < 32; j++)
            fa[i][j] = fa[i - 1][j] + fa[i][j];
}
__attribute__((noinline)) static void row_copy_shift(void) {
    for (int i = 0; i < 7; i++)
        for (int j = 0; j < 32; j++)
            fa[i + 1][j] = fa[i][j];
}
__attribute__((noinline)) static void flat_shift(float *p, int ld) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 32; j++)
            p[(i + 1) * ld + j] = p[i * ld + j] * 2.0f;
}

static int fails;
static void fill(void) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 64; j++) {
            fa[i][j] = (float)(i * 100 + j);
            fb[i][j] = 1.0f;
            fo[i][j] = -7.0f;
            da[i][j] = (double)(i + j);
            db[i][j] = 2.0;
            do_[i][j] = -7.0;
            ia[i][j] = -1000000 - i * 100 - j;
            ib[i][j] = 3;
            io[i][j] = -7;
        }
    for (int i = 0; i < 512; i++)
        flat[i] = (float)i;
}
static void check_row(const char *name, int trip) {
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < 64; j++) {
            float want = (j < trip) ? fa[i][j] + fb[i][j] : -7.0f;
            if (fo[i][j] != want) {
                printf("FAIL %s [%d][%d] got %f want %f\n", name, i, j,
                       (double)fo[i][j], (double)want);
                fails++;
                return;
            }
        }
}

int main(void) {
    fill();
    rows_f();
    check_row("rows_f", 32);
    fill();
    rows_d();
    if (do_[7][31] != 76.0 || do_[7][32] != -7.0) {
        printf("FAIL rows_d %f %f\n", do_[7][31], do_[7][32]);
        fails++;
    }
    fill();
    rows_i();
    if (io[7][31] != -1000728 || io[7][32] != -7) {
        printf("FAIL rows_i %d %d\n", io[7][31], io[7][32]);
        fails++;
    }
    fill();
    rows_ptr(fo, fa, fb, 8);
    check_row("rows_ptr", 32);
    fill();
    memset(fo, 0, sizeof fo);
    rows_flat(&fo[0][0], &fa[0][0], &fb[0][0], 8, 64);
    if (fo[7][31] != 732.0f || fo[7][32] != 0.0f) {
        printf("FAIL rows_flat %f %f\n", (double)fo[7][31], (double)fo[7][32]);
        fails++;
    }
    fill();
    rows_rt(fo, fa, fb, 8, 20);
    check_row("rows_rt20", 20);
    fill();
    rows_rt(fo, fa, fb, 8, 0);
    check_row("rows_rt0", 0);
    fill();
    rows_rt(fo, fa, fb, 8, -3);
    check_row("rows_rtneg", 0);
    fill();
    one_row(3);
    if (fo[3][31] != 332.0f || fo[3][32] != -7.0f || fo[4][0] != -7.0f) {
        printf("FAIL one_row %f %f %f\n", (double)fo[3][31],
               (double)fo[3][32], (double)fo[4][0]);
        fails++;
    }
    fill();
    rows_tail();
    check_row("rows_tail", 33);
    fill();
    rows_offset();
    if (fo[7][35] != 736.0f || fo[7][36] != -7.0f || fo[7][3] != -7.0f) {
        printf("FAIL rows_offset %f %f %f\n", (double)fo[7][35],
               (double)fo[7][36], (double)fo[7][3]);
        fails++;
    }
    fill();
    rows_local();
    if (fo[0][0] != 316.0f || fo[0][1] != -7.0f) {
        printf("FAIL rows_local %f %f\n", (double)fo[0][0], (double)fo[0][1]);
        fails++;
    }
    fill();
    row_copy();
    if (fo[7][31] != 731.0f || fo[7][32] != -7.0f) {
        printf("FAIL row_copy %f %f\n", (double)fo[7][31], (double)fo[7][32]);
        fails++;
    }
    fill();
    row_scale_inplace();
    if (fa[7][31] != 1462.0f || fa[7][32] != 732.0f) {
        printf("FAIL row_scale %f %f\n", (double)fa[7][31], (double)fa[7][32]);
        fails++;
    }
    fill();
    if (row_reduce_i(3) != -32010096) {
        printf("FAIL row_reduce_i %d\n", row_reduce_i(3));
        fails++;
    }
    /* Constant-cloned row index: the row term 3*256 is constant-by-
     * constant arithmetic and must stay scalar (Sprint 671 splat fix). */
    if (row_reduce_i(3) != -32010096 || one_row_const() != 0) {
        printf("FAIL const row\n");
        fails++;
    }
    if (row_reduce_long(3) != -32010096L) {
        printf("FAIL row_reduce_long %ld\n", row_reduce_long(3));
        fails++;
    }
    /* Sequential controls. */
    fill();
    row_changes();
    if (fo[0][0] != 1.0f || fo[1][1] != 102.0f || fo[7][31] != 732.0f) {
        printf("FAIL row_changes %f %f %f\n", (double)fo[0][0],
               (double)fo[1][1], (double)fo[7][31]);
        fails++;
    }
    fill();
    in_place_shift();
    if (fa[0][1] != 0.0f || fa[0][2] != 0.0f || fa[0][32] != 0.0f) {
        printf("FAIL in_place_shift %f %f %f\n", (double)fa[0][1],
               (double)fa[0][2], (double)fa[0][32]);
        fails++;
    }
    fill();
    row_stencil();
    if (fa[1][0] != 100.0f || fa[7][31] != 3048.0f) {
        printf("FAIL row_stencil %f %f\n", (double)fa[1][0], (double)fa[7][31]);
        fails++;
    }
    fill();
    row_copy_shift();
    if (fa[1][0] != 0.0f || fa[7][31] != 31.0f) {
        printf("FAIL row_copy_shift %f %f\n", (double)fa[1][0],
               (double)fa[7][31]);
        fails++;
    }
    fill();
    flat_shift(flat, 2);
    if (flat[2] != 0.0f || flat[34] != 0.0f || flat[100] != 100.0f) {
        printf("FAIL flat_shift %f %f %f\n", (double)flat[2],
               (double)flat[34], (double)flat[100]);
        fails++;
    }

    if (fails) {
        printf("98_vec_leading_dim: %d failures\n", fails);
        return 1;
    }
    printf("98_vec_leading_dim: ok\n");
    return 0;
}
