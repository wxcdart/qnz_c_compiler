/* Sprint 569: _Atomic _Complex float compound assignment is a
 * hardware RMW (width-8 CAS loop on 64-bit targets; the Sprint 539
 * exclusion kept it on the value-correct plain load/compute/store).
 * Sprint 574: _Complex double compound is a 128-bit CAS loop
 * (cmpxchg16b / ldaxp-stlxp; lock pool on RISC-V64) and _Complex
 * long double compound is a hashed spinlock-pool RMW. The
 * contention totals are exact only if every += / -= is atomic. */
#include <complex.h>
#include <pthread.h>
#include <stdio.h>

static _Atomic _Complex float gsum = 0.0f + 0.0f * I;
static _Atomic _Complex double dsum = 0.0 + 0.0 * I;
static _Atomic _Complex long double ldsum;
_Static_assert(_Alignof(_Atomic _Complex double) == 16, "cas128 alignment");
struct Holder { _Atomic _Complex float z; };
static struct Holder holder = {0.0f + 0.0f * I};
static int idx_calls;
static int idx(void) { idx_calls++; return 1; }

static void *add_work(void *arg) {
    (void)arg;
    for (int i = 0; i < 50000; i++) gsum += 1.0f + 2.0f * I;
    return 0;
}
static void *dadd_work(void *arg) {
    (void)arg;
    for (int i = 0; i < 50000; i++) {
        dsum += 1.0 + 2.0 * I;
        ldsum += 1.0L + 2.0L * I;
    }
    return 0;
}
static void *sub_work(void *arg) {
    (void)arg;
    for (int i = 0; i < 50000; i++) {
        gsum -= 1.0f + 2.0f * I;
        holder.z += 0.5f - 0.25f * I;
    }
    return 0;
}

static int feq(_Complex float z, float re, float im) {
    return crealf(z) == re && cimagf(z) == im;
}
static int deq(_Complex double z, double re, double im) {
    return creal(z) == re && cimag(z) == im;
}

int main(void) {
    int ok = 1;
    volatile float vr = 3.0f, vi = 4.0f;

    /* _Complex float value shapes (gcc-oracle semantics). */
    _Atomic _Complex float f = 1.0f + 2.0f * I;
    f += vr + vi * I;                 /* 4+6i */
    f -= 1.0f * I;                    /* 4+5i */
    f *= 2.0f;                        /* 8+10i */
    f /= 4.0f;                        /* 2+2.5i */
    ok &= feq(f, 2.0f, 2.5f);

    _Atomic _Complex float m = 1.0f + 2.0f * I;
    m *= 3.0f + 4.0f * I;             /* -5+10i */
    ok &= feq(m, -5.0f, 10.0f);

    _Atomic _Complex float d = 4.0f + 2.0f * I;
    d /= 1.0f + 1.0f * I;             /* 3-1i */
    ok &= feq(d, 3.0f, -1.0f);

    /* Scalar and wider-complex RHS. */
    _Atomic _Complex float s = 2.0f + 2.0f * I;
    s += 3;                           /* 5+2i */
    s *= 2.5;                         /* 12.5+5i */
    s += 1.0 + 2.0 * I;               /* 13.5+7i */
    ok &= feq(s, 13.5f, 7.0f);

    /* Member, index (address evaluated once), deref, result value. */
    struct Holder h;
    h.z = 1.0f + 1.0f * I;            /* brace init of a _Complex float
                                        * member is a pre-existing bug */
    h.z *= 1.0f + 1.0f * I;           /* 0+2i */
    ok &= feq(h.z, 0.0f, 2.0f);
    _Atomic _Complex float arr[4] = {0};
    arr[idx()] += 3.0f + 4.0f * I;
    ok &= feq(arr[1], 3.0f, 4.0f) && idx_calls == 1;
    _Atomic _Complex float *p = &arr[1];
    *p -= 1.0f + 1.0f * I;            /* 2+3i */
    ok &= feq(arr[1], 2.0f, 3.0f);
    _Complex float rv = (f += 1.0f);  /* 3+2.5i */
    ok &= feq(rv, 3.0f, 2.5f) && feq(f, 3.0f, 2.5f);

    /* _Complex double / long double value shapes. */
    _Atomic _Complex double dd = 1.0 + 2.0 * I;
    dd += 3.0 + 4.0 * I;              /* 4+6i */
    dd *= 1.0 + 1.0 * I;              /* -2+10i */
    dd -= 2.0 * I;                    /* -2+8i */
    dd /= 2.0;                        /* -1+4i */
    ok &= deq(dd, -1.0, 4.0);
    _Atomic _Complex double dq = 6.0 + 8.0 * I;
    dq /= 3.0 + 4.0 * I;              /* 2+0i */
    ok &= deq(dq, 2.0, 0.0);
    _Atomic _Complex long double ld = 1.0L + 2.0L * I;
    ld += 3.0L + 4.0L * I;            /* 4+6i */
    ld *= 2.0L;                       /* 8+12i */
    _Complex long double lv = ld;
    ok &= creall(lv) == 8.0L && cimagl(lv) == 12.0L;

    /* Contention: exact totals only with a real RMW. */
    pthread_t t[8];
    for (int i = 0; i < 8; i++) pthread_create(&t[i], 0, add_work, 0);
    for (int i = 0; i < 8; i++) pthread_join(t[i], 0);
    ok &= feq(gsum, 400000.0f, 800000.0f);

    for (int i = 0; i < 8; i++) pthread_create(&t[i], 0, sub_work, 0);
    for (int i = 0; i < 8; i++) pthread_join(t[i], 0);
    ok &= feq(gsum, 0.0f, 0.0f) && feq(holder.z, 200000.0f, -100000.0f);

    for (int i = 0; i < 8; i++) pthread_create(&t[i], 0, dadd_work, 0);
    for (int i = 0; i < 8; i++) pthread_join(t[i], 0);
    ok &= ((unsigned long)&dsum & 15) == 0;
    ok &= deq(dsum, 400000.0, 800000.0);
    _Complex long double ldv = ldsum;
    ok &= creall(ldv) == 400000.0L && cimagl(ldv) == 800000.0L;

    _Complex float gv = gsum, hv = holder.z;
    printf("f=%.1f%+.1fi g=%.1f%+.1fi h=%.1f%+.1fi ok=%d\n",
           (double)crealf(f), (double)cimagf(f),
           (double)crealf(gv), (double)cimagf(gv),
           (double)crealf(hv), (double)cimagf(hv), ok);
    return ok ? 0 : 1;
}
