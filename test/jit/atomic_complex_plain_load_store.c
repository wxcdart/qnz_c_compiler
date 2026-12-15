/* Sprint 579: plain atomic load/store of wide _Complex objects.
 * Plain reads snapshot the whole object and plain stores write it
 * whole through the Sprint 574 mechanism (CAS128 x86-64/AArch64,
 * lock pool RISC-V64/long double, width-8 float), so they cannot
 * tear against a compound writer. __atomic_load_n/store_n/
 * exchange_n/compare_exchange on a 16/32-byte complex pointee
 * previously fell back to width 4 and stored garbage. */
#include <complex.h>
#include <stdatomic.h>
#include <stdio.h>

static _Atomic _Complex double z;
static _Atomic _Complex float zf;
static _Atomic _Complex long double zl;
struct H { _Atomic _Complex double m; };
static struct H h;

static int param_ok(_Atomic _Complex double z) {
    _Complex double v = z;
    return creal(v) == 6.0 && cimag(v) == 8.0;
}

int main(void) {
    z = 1.0 + 2.0 * I;
    _Complex double v = z;
    printf("plain %g %g\n", creal(v), cimag(v));
    atomic_store(&z, 3.0 + 4.0 * I);
    v = atomic_load(&z);
    printf("generic %g %g\n", creal(v), cimag(v));
    _Complex double old = atomic_exchange(&z, 5.0 + 6.0 * I);
    v = z;
    printf("xchg %g %g now %g %g\n", creal(old), cimag(old), creal(v), cimag(v));
    _Complex double exp = 5.0 + 6.0 * I;
    int ok = atomic_compare_exchange_strong(&z, &exp, 7.0 + 8.0 * I);
    v = z;
    printf("cas %d %g %g\n", ok, creal(v), cimag(v));
    exp = 9.0 + 9.0 * I;
    ok = atomic_compare_exchange_strong(&z, &exp, 1.0 + 1.0 * I);
    v = z;
    printf("casfail %d %g %g exp %g %g\n", ok, creal(v), cimag(v),
           creal(exp), cimag(exp));
    zf = 1.5f + 2.5f * I;
    atomic_store(&zf, 3.5f + 4.5f * I);
    _Complex float vf = atomic_load(&zf);
    printf("float %g %g\n", (double)crealf(vf), (double)cimagf(vf));
    zl = 5.0L + 6.0L * I;
    _Complex long double w = zl;
    printf("ld plain %g %g\n", (double)creall(w), (double)cimagl(w));
    atomic_store(&zl, 7.0L + 8.0L * I);
    w = atomic_load(&zl);
    printf("ld generic %g %g\n", (double)creall(w), (double)cimagl(w));
    h.m = 11.0 + 12.0 * I;
    v = h.m;
    printf("member %g %g\n", creal(v), cimag(v));
    _Atomic _Complex double lz;
    lz = 13.0 + 14.0 * I;
    v = lz;
    printf("local %g %g\n", creal(v), cimag(v));
    z = 2.5;
    v = z;
    printf("scalar %g %g\n", creal(v), cimag(v));
    printf("param %d\n", param_ok(6.0 + 8.0 * I));
    return 0;
}
