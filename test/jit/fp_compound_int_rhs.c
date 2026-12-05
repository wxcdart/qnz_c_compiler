/* Regression: compound assignment to a float/double lvalue with an integer
 * right-hand side must convert the RHS as C requires (u64/int128 aware, and
 * rounded to float before use) at every lvalue form. A global `gd += 7` used
 * to store 7; deref/array/member sites converted the raw temp. */
struct T { float f; double d; };
static float gf = 1.5f;
static double gd = 2.5;
static float ga[2] = { 1.0f, 2.0f };
static double gda[2] = { 1.0, 2.0 };

static int fail(int n) { return n; }

int main(void) {
    volatile long J = 4611686293305295360L;        /* 2^62 + 2^38 + 2^9 */
    volatile long L = 5000000001L;
    volatile unsigned long U = 18446744073709551615UL;
    volatile int i = 1;
    volatile __int128 W = ((__int128)1 << 70) + 12345;
    float lf = 0.0f; double ld = 0.0;
    float la[2] = { 0.0f, 0.0f };
    float *p = la; double d2[2] = { 0.0, 0.0 }; double *q = d2;
    struct T st = { 0.0f, 0.0 }; struct T *sp = &st;

    gd += 7; if (gd != 9.5) return fail(1);
    gf += 7; if (gf != 8.5f) return fail(2);
    gd *= i; if (gd != 9.5) return fail(3);
    gd -= L; if (gd != 9.5 - 5000000001.0) return fail(4);

    /* float destination: J must round once (to float), not via double */
    lf += J;       if (lf != 0x1.000002p+62f) return fail(5);
    la[i] += J;    if (la[1] != 0x1.000002p+62f) return fail(6);
    *p += J;       if (la[0] != 0x1.000002p+62f) return fail(7);
    p[i] += J;     if (la[1] != 2 * 0x1.000002p+62f) return fail(8);
    st.f += J;     if (st.f != 0x1.000002p+62f) return fail(9);
    sp->f += J;    if (st.f != 2 * 0x1.000002p+62f) return fail(10);
    gf = 0; gf += J; if (gf != 0x1.000002p+62f) return fail(11);
    ga[i] += J;    if (ga[1] != 2.0f + 0x1.000002p+62f) return fail(12);

    /* unsigned 64-bit RHS */
    ld += U;       if (ld != 0x1p+64) return fail(13);
    d2[i] += U;    if (d2[1] != 0x1p+64) return fail(14);
    *q += U;       if (d2[0] != 0x1p+64) return fail(15);
    st.d += U;     if (st.d != 0x1p+64) return fail(16);
    sp->d += U;    if (st.d != 2 * 0x1p+64) return fail(17);
    gda[i] += U;   if (gda[1] != 2.0 + 0x1p+64) return fail(18);

    /* __int128 RHS */
    ld = 0; ld += W;   if (ld != 0x1p+70) return fail(19);
    lf = 0; lf += W;   if (lf != 0x1p+70f) return fail(20);
    d2[i] = 0; d2[i] += W; if (d2[1] != 0x1p+70) return fail(21);
    st.f = 0; st.f += W;   if (st.f != 0x1p+70f) return fail(22);
    return 0;
}
