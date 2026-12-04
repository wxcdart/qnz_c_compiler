/* __float128 implicit conversions (quad model, x86-64): assignment,
 * declaration initializers, returns and call arguments converting a
 * quad source to a non-quad type must run the tf conversion helpers -
 * the address-form object's address is NOT the value. Also covers
 * brace initializers with __float128 members/elements (the element
 * store must copy all 16 bytes, not the double model into the low
 * half). Found by the isa128 differential gate (int128_float128.c
 * line 75) after the P1 model flip: only explicit casts converted.
 *
 * Self-checking: prints FAIL <line> and exits 1 on the first mismatch,
 * otherwise prints PASS. */
#include <stdio.h>

static int fails = 0;
#define CHK(cond, ...) do { if (!(cond)) { \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); \
    fails = 1; return 1; } } while (0)

typedef struct { int a; __float128 f; int b; } S;
typedef struct { __float128 f; } Q;

static int ret_int(__float128 q) { return q; }
static double ret_double(__float128 q) { return q; }
static void arg_vals(double d, int i, float f, _Bool b, double *od, int *oi) {
    *od = d; *oi = i;
    if (f != 9.0f) { printf("FAIL arg f=%f\n", (double)f); fails = 1; }
    if (!b) { printf("FAIL arg b=0\n"); fails = 1; }
}

int main(void) {
    __float128 q = 9.0Q;

    /* declaration initializers */
    int iv = q;
    CHK(iv == 9, "iv=%d", iv);
    int ivc = (__float128)9.0;
    CHK(ivc == 9, "ivc=%d", ivc);
    long long ll = q;
    CHK(ll == 9, "ll=%lld", ll);
    unsigned u = (__float128)4294967295.0Q;
    CHK(u == 4294967295u, "u=%u", u);
    double dd = q;
    CHK(dd == 9.0, "dd=%f", dd);
    float ff = q;
    CHK(ff == 9.0f, "ff=%f", (double)ff);
    /* _Bool targets are not checked here: zerocc canonicalizes _Bool
     * locals to a plain byte type and does not normalize ANY source
     * type's conversion to _Bool (a pre-existing, quad-independent
     * bug - `_Bool b = 9.5;` also stores 9). Where the type IS seen
     * as _Bool (explicit casts, _Bool parameters) the quad conversion
     * normalizes correctly via __builtin-style bool conversion. */

    /* plain assignment + array element */
    int a; a = q;
    CHK(a == 9, "a=%d", a);
    double da; da = q;
    CHK(da == 9.0, "da=%f", da);
    int arr[1]; arr[0] = q;
    CHK(arr[0] == 9, "arr=%d", arr[0]);

    /* compound assignment (computed in quad, converted back) */
    int ca = 1; ca += q;
    CHK(ca == 10, "ca=%d", ca);
    int cm = 3; cm *= q;
    CHK(cm == 27, "cm=%d", cm);
    double cd = 1.5; cd += q;
    CHK(cd == 10.5, "cd=%f", cd);
    int cn = -1; cn += (__float128)0.5Q;
    CHK(cn == 0, "cn=%d", cn);   /* (int)(-1 + 0.5) == 0, not -1 */

    /* returns and call arguments */
    CHK(ret_int(q) == 9, "ret_int");
    CHK(ret_double(q) == 9.0, "ret_double");
    { double od; int oi; arg_vals(q, q, q, q, &od, &oi);
      CHK(od == 9.0 && oi == 9, "args od=%f oi=%d", od, oi); }
    if (fails) return 1;

    /* negative + fractional values convert like the cast does */
    int nv = (__float128)(-3.75Q);
    CHK(nv == -3, "nv=%d", nv);
    double nd = (__float128)(-3.75Q);
    CHK(nd == -3.75, "nd=%f", nd);

    /* brace initializers with quad members/elements */
    S s = { 10, 2.5, 20 };
    CHK(s.a == 10 && (double)s.f == 2.5 && s.b == 20, "s.f=%f", (double)s.f);
    S sd = { .a = 1, .f = 3.5Q, .b = 2 };
    CHK((double)sd.f == 3.5, "sd.f=%f", (double)sd.f);
    Q sq = { 4.5 };
    CHK((double)sq.f == 4.5, "sq.f=%f", (double)sq.f);
    __float128 qa[2] = { 1.5Q, 2.5 };
    CHK((double)qa[0] == 1.5 && (double)qa[1] == 2.5, "qa");

    printf("PASS\n");
    return 0;
}
