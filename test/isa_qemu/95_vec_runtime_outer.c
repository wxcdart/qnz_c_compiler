/* Sprint 666: runtime-bound outer-loop collapse vectorization.
 * Perfectly nested zero-init signed `<` loops with a runtime outer
 * and/or inner int bound flatten to a clamped product bound
 * (max(n,0)*max(m,0)) computed in the preheader, so the vectorizer
 * sees one runtime trip count. Negative/zero/sub-width/tail bounds
 * must match the scalar nest exactly, including canaries past the
 * last written element; bound writes, address-taken bounds, global
 * bounds, counter final values, `<=` and nonzero-init shapes keep
 * their original semantics. The CMP/COND_SET/JE header shape is the
 * one collapse actually sees (Sprint 646 read only JCOND and
 * silently disabled constant-bound collapse too).
 * Correctness is the scalar model on every target -O0..-O3. */
#include <stdio.h>

static float fa[8192], fb[8192], fo[8192];
static double da[4096], db[4096], do_[4096];
static int ia[8192], ib[8192], io[8192];
static unsigned char ca[8192], co[8192];
static short sa[8192], so[8192];
static int gn;

__attribute__((noinline)) static void rt_outer(float *o, const float *a,
                                               const float *b, int n) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < 3; j++)
            o[i * 3 + j] = a[i * 3 + j] + b[i * 3 + j];
}
__attribute__((noinline)) static void rt_inner(float *o, const float *a,
                                               const float *b, int m) {
    for (int i = 0; i < 64; i++)
        for (int j = 0; j < m; j++)
            o[i * m + j] = a[i * m + j] + b[i * m + j];
}
__attribute__((noinline)) static void rt_both(float *o, const float *a,
                                              const float *b, int n, int m) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < m; j++)
            o[i * m + j] = a[i * m + j] + b[i * m + j];
}
__attribute__((noinline)) static void rt_both_d(double *o, const double *a,
                                                const double *b, int n, int m) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < m; j++)
            o[i * m + j] = a[i * m + j] + b[i * m + j];
}
__attribute__((noinline)) static void rt_both_i(int *o, const int *a,
                                                const int *b, int n, int m) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < m; j++)
            o[i * m + j] = a[i * m + j] * 3 + b[i * m + j];
}
__attribute__((noinline)) static void rt_sibling(float *o, const float *a,
                                                 const float *b, int n, int m) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < 3; j++)
            o[i * 3 + j] = a[i * 3 + j] + b[i * 3 + j];
    for (int i = 0; i < 64; i++)
        for (int j = 0; j < m; j++)
            o[1000 + i * m + j] = a[1000 + i * m + j] + b[1000 + i * m + j];
}
__attribute__((noinline)) static void rt_offset(int *o, const int *a, int n) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < 5; j++)
            o[400 + i * 5 + j] = a[400 + i * 5 + j] * 2;
}
__attribute__((noinline)) static void rt_char(unsigned char *o,
                                              const unsigned char *a,
                                              int n, int m) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < m; j++)
            o[i * m + j] = (unsigned char)(a[i * m + j] + 1);
}
__attribute__((noinline)) static void rt_short(short *o, const short *a,
                                               int n, int m) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < m; j++)
            o[i * m + j] = (short)(a[i * m + j] * 2);
}
__attribute__((noinline)) static void rt_inplace(float *a, const float *b,
                                                 int n, int m) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < m; j++)
            a[i * m + j] += b[i * m + j];
}
/* Controls that must keep nest semantics. */
__attribute__((noinline)) static int rt_final_values(int n, int m) {
    int i, j;
    for (i = 0; i < n; i++)
        for (j = 0; j < m; j++)
            io[i * m + j] = ia[i * m + j] + ib[i * m + j];
    return i * 1000 + j;
}
__attribute__((noinline)) static void rt_bound_write(float *o,
                                                     const float *a, int n) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < 3; j++) {
            o[i * 3 + j] = a[i * 3 + j];
            if (j == 2) n = 2;
        }
}
__attribute__((noinline)) static void rt_addr_taken(float *o,
                                                    const float *a, int n) {
    int *p = &n;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < 3; j++) {
            o[i * 3 + j] = a[i * 3 + j];
            if (j == 2) *p = 2;
        }
}
__attribute__((noinline)) static void rt_global_bound(float *o,
                                                      const float *a) {
    for (int i = 0; i < gn; i++)
        for (int j = 0; j < 3; j++)
            o[i * 3 + j] = a[i * 3 + j];
}
__attribute__((noinline)) static void rt_le(float *o, const float *a, int n) {
    for (int i = 0; i <= n; i++)
        for (int j = 0; j < 3; j++)
            o[i * 3 + j] = a[i * 3 + j];
}
__attribute__((noinline)) static void rt_nonzero_init(float *o,
                                                      const float *a, int n) {
    for (int i = 2; i < n; i++)
        for (int j = 0; j < 3; j++)
            o[i * 3 + j] = a[i * 3 + j];
}
__attribute__((noinline)) static void rt_long_index(float *o, const float *a,
                                                    int n, int m) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < m; j++)
            o[(long)i * m + j] = a[(long)i * m + j];
}

static int fails;
static void fill(void) {
    for (int i = 0; i < 8192; i++) {
        fa[i] = i * 0.5f - 100.0f;
        fb[i] = 1.25f;
        ia[i] = i - 500;
        ib[i] = 7;
        ca[i] = (unsigned char)(i & 63);
        sa[i] = (short)(i % 100 - 50);
        fo[i] = -999.0f;
        io[i] = -999;
        co[i] = 0xEE;
        so[i] = -999;
    }
    for (int i = 0; i < 4096; i++) {
        da[i] = i * 0.25 - 10.0;
        db[i] = 2.5;
        do_[i] = -999.0;
    }
}
static void chk_f(const char *tag, int tot) {
    for (int i = 0; i < tot; i++)
        if (fo[i] != fa[i] + fb[i]) {
            printf("FAIL %s i=%d\n", tag, i);
            fails++;
            return;
        }
    if (fo[tot] != -999.0f) {
        printf("FAIL %s canary tot=%d\n", tag, tot);
        fails++;
    }
}

int main(void) {
    static const int ns[] = {-5, -1, 0, 1, 2, 3, 5, 17, 64, 100};
    static const int ms[] = {-3, -1, 0, 1, 2, 3, 5, 7, 16, 33};
    for (unsigned a = 0; a < sizeof(ns) / sizeof(ns[0]); a++) {
        fill();
        rt_outer(fo, fa, fb, ns[a]);
        chk_f("outer", ns[a] > 0 ? ns[a] * 3 : 0);
    }
    for (unsigned b = 0; b < sizeof(ms) / sizeof(ms[0]); b++) {
        fill();
        rt_inner(fo, fa, fb, ms[b]);
        chk_f("inner", ms[b] > 0 ? 64 * ms[b] : 0);
    }
    for (unsigned a = 0; a < sizeof(ns) / sizeof(ns[0]); a++)
        for (unsigned b = 0; b < sizeof(ms) / sizeof(ms[0]); b++) {
            int tot = (ns[a] > 0 && ms[b] > 0) ? ns[a] * ms[b] : 0;
            fill();
            rt_both(fo, fa, fb, ns[a], ms[b]);
            chk_f("both", tot);
            fill();
            rt_both_i(io, ia, ib, ns[a], ms[b]);
            for (int i = 0; i < tot; i++)
                if (io[i] != ia[i] * 3 + ib[i]) {
                    printf("FAIL both_i n=%d m=%d i=%d\n", ns[a], ms[b], i);
                    fails++;
                    break;
                }
            if (io[tot] != -999) {
                printf("FAIL both_i canary n=%d m=%d\n", ns[a], ms[b]);
                fails++;
            }
            fill();
            rt_both_d(do_, da, db, ns[a], ms[b]);
            for (int i = 0; i < tot; i++)
                if (do_[i] != da[i] + db[i]) {
                    printf("FAIL both_d n=%d m=%d i=%d\n", ns[a], ms[b], i);
                    fails++;
                    break;
                }
            if (do_[tot] != -999.0) {
                printf("FAIL both_d canary n=%d m=%d\n", ns[a], ms[b]);
                fails++;
            }
        }
    fill();
    rt_sibling(fo, fa, fb, 37, 5);
    chk_f("sibling1", 111);
    for (int i = 0; i < 320; i++)
        if (fo[1000 + i] != fa[1000 + i] + fb[1000 + i]) {
            printf("FAIL sibling2 i=%d\n", i);
            fails++;
            break;
        }
    fill();
    rt_offset(io, ia, 37);
    for (int i = 0; i < 185; i++)
        if (io[400 + i] != ia[400 + i] * 2) {
            printf("FAIL offset i=%d\n", i);
            fails++;
            break;
        }
    fill();
    rt_char(co, ca, 37, 5);
    for (int i = 0; i < 185; i++)
        if (co[i] != (unsigned char)(ca[i] + 1)) {
            printf("FAIL char i=%d\n", i);
            fails++;
            break;
        }
    fill();
    rt_short(so, sa, 37, 5);
    for (int i = 0; i < 185; i++)
        if (so[i] != (short)(sa[i] * 2)) {
            printf("FAIL short i=%d\n", i);
            fails++;
            break;
        }
    fill();
    rt_inplace(fa, fb, 37, 5);
    for (int i = 0; i < 185; i++)
        if (fa[i] != i * 0.5f - 100.0f + 1.25f) {
            printf("FAIL inplace i=%d\n", i);
            fails++;
            break;
        }
    fill();
    if (rt_final_values(10, 3) != 10003) {
        printf("FAIL final values\n");
        fails++;
    }
    fill();
    rt_bound_write(fo, fa, 10);
    for (int i = 0; i < 6; i++)
        if (fo[i] != fa[i]) {
            printf("FAIL bound_write i=%d\n", i);
            fails++;
            break;
        }
    if (fo[6] != -999.0f) {
        printf("FAIL bound_write canary\n");
        fails++;
    }
    fill();
    rt_addr_taken(fo, fa, 10);
    for (int i = 0; i < 6; i++)
        if (fo[i] != fa[i]) {
            printf("FAIL addr_taken i=%d\n", i);
            fails++;
            break;
        }
    if (fo[6] != -999.0f) {
        printf("FAIL addr_taken canary\n");
        fails++;
    }
    fill();
    gn = 37;
    rt_global_bound(fo, fa);
    for (int i = 0; i < 111; i++)
        if (fo[i] != fa[i]) {
            printf("FAIL global i=%d\n", i);
            fails++;
            break;
        }
    fill();
    rt_le(fo, fa, 10);
    for (int i = 0; i < 33; i++)
        if (fo[i] != fa[i]) {
            printf("FAIL le i=%d\n", i);
            fails++;
            break;
        }
    fill();
    rt_nonzero_init(fo, fa, 10);
    for (int i = 6; i < 30; i++)
        if (fo[i] != fa[i]) {
            printf("FAIL nonzero_init i=%d\n", i);
            fails++;
            break;
        }
    if (fo[0] != -999.0f) {
        printf("FAIL nonzero_init canary\n");
        fails++;
    }
    fill();
    rt_long_index(fo, fa, 37, 5);
    for (int i = 0; i < 185; i++)
        if (fo[i] != fa[i]) {
            printf("FAIL long_index i=%d\n", i);
            fails++;
            break;
        }

    if (fails) {
        printf("95_vec_runtime_outer: %d failures\n", fails);
        return 1;
    }
    printf("95_vec_runtime_outer: ok\n");
    return 0;
}
