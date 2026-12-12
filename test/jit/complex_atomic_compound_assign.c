/* Atomic compound assignment from a complex RHS (Sprint 522).
 * _Atomic scalar op= cx must do the math in the common complex type
 * and convert the result back (real part), and _Atomic _Complex
 * op= cx must do full complex arithmetic. The pre-fix atomic path
 * bypassed the complex-to-scalar conversion and consumed the complex
 * object's address as the operand (address-like garbage), and atomic
 * complex division stored a zero imaginary part. Volatile inputs keep
 * the runtime paths from folding away. */
#include <complex.h>
#include <stdatomic.h>
#include <stdio.h>

volatile double vr = 3.0, vi = 4.0;
_Atomic _Complex double gac = 6.0 + 8.0 * I;

static int atomic_param_ok(_Atomic _Complex double z)
{
    _Complex double v = z;
    return creal(v) == 6.0 && cimag(v) == 8.0 && sizeof z == 16;
}

static int close_to(_Complex double z, double re, double im)
{
    double dr = creal(z) - re, di = cimag(z) - im;
    if (dr < 0) dr = -dr;
    if (di < 0) di = -di;
    return dr < 1e-9 && di < 1e-9;
}

int main(void)
{
    _Complex double cx = vr + vi * I; /* 3+4i */
    int ok = 1;

    _Atomic int ai = 10; ai += cx;    /* 13 */
    _Atomic int ai2 = 10; ai2 *= cx;  /* 30 */
    _Atomic int ai3 = 10; ai3 -= cx;  /* 7 */
    _Atomic int ai4 = 10; ai4 /= cx;  /* real(10/(3+4i)) = 1.2 -> 1 */
    ok &= (int)ai == 13 && (int)ai2 == 30 && (int)ai3 == 7 &&
          (int)ai4 == 1;

    _Atomic double ad = 1.5; ad += cx;  /* 4.5 */
    _Atomic double ad2 = 10.0; ad2 /= cx; /* 1.2 */
    ok &= (double)ad == 4.5 &&
          (double)ad2 > 1.2 - 1e-9 && (double)ad2 < 1.2 + 1e-9;

    _Atomic _Complex double ac = 1.0 + 1.0 * I;
    ac += cx;                         /* 4+5i */
    ac /= cx;                         /* 1.28-0.04i (pre-fix: 0.48+0i) */
    _Complex double acv = ac;
    ok &= close_to(acv, 1.28, -0.04);

    _Atomic _Complex double am = 1.0 + 1.0 * I;
    am *= cx;                         /* (1+i)(3+4i) = -1+7i */
    _Complex double amv = am;
    ok &= close_to(amv, -1.0, 7.0);

    _Atomic _Complex double as = 4.0 + 5.0 * I;
    as -= cx;                         /* 1+1i */
    _Complex double asv = as;
    ok &= close_to(asv, 1.0, 1.0);

    /* Atomic members and a global atomic complex object. */
    struct SM { _Atomic int x; _Atomic _Complex double z; double d; } sm =
        {10, 6.0 + 8.0 * I, 2.5};
    sm.x += cx;                       /* 13 */
    sm.z /= cx;                       /* 2+0i */
    _Complex double smv = sm.z;
    gac /= cx;                        /* 2+0i */
    _Complex double gv = gac;
    ok &= (int)sm.x == 13 && close_to(smv, 2.0, 0.0) && sm.d == 2.5 &&
          close_to(gv, 2.0, 0.0) && atomic_param_ok(6.0 + 8.0 * I);

    printf("ai=%d ai2=%d ai3=%d ai4=%d ad=%.2f ad2=%.4f "
           "ac=%.4f%+.4fi am=%.4f%+.4fi as=%.4f%+.4fi ok=%d\n",
           (int)ai, (int)ai2, (int)ai3, (int)ai4, (double)ad, (double)ad2,
           creal(acv), cimag(acv), creal(amv), cimag(amv),
           creal(asv), cimag(asv), ok);
    return ok ? 0 : 1;
}
