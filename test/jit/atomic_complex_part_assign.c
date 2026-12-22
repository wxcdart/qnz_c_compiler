/* Sprint 978: __real__/__imag__ assignment on _Atomic _Complex stored
 * through the loaded value instead of the object address (silent no-op /
 * wild store). Host gcc segfaults on the construct, so the host build
 * (make test) takes the atomic_store equivalent; zerocc JIT/AOT runs
 * the part assignments. */
#include <complex.h>
#include <stdatomic.h>
#include <stdio.h>

static _Atomic double _Complex g;

int main(void) {
    _Atomic double _Complex ac;
    atomic_store(&ac, 1 + 2 * I);
    atomic_store(&g, 1 + 2 * I);
#ifdef __ZEROCC__
    __real__(ac) = 5;
    __imag__(ac) = 7;
    __real__(g) = 3;
#else
    atomic_store(&ac, 5 + 7 * I);
    atomic_store(&g, 3 + 2 * I);
#endif
    double _Complex v = atomic_load(&ac);
    double _Complex w = atomic_load(&g);
    printf("%.0f %.0f %.0f %.0f\n", creal(v), cimag(v), creal(w), cimag(w));
    return !(creal(v) == 5 && cimag(v) == 7 && creal(w) == 3 && cimag(w) == 2);
}
