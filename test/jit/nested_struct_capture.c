/* Sprint 579: aggregate captures in nested functions are
 * by-reference. By-value marshalling disagreed three ways (caller
 * one GP unit, callee chunk/MEMORY layout, trampoline hidden
 * pointer) and segfaulted; GNU nested functions alias the enclosing
 * object, so writes and &p identity must hold. */
#include <complex.h>
#include <stdio.h>

struct P { long a, b, c; };
struct Small { int x, y; };

static long take_p(struct P p) { return p.a + p.b + p.c; }

int main(void) {
    struct P p = {10, 20, 30};
    long k = 5;
    int arr[4] = {1, 2, 3, 4};
    _Complex double z = 1.5 + 2.5 * I;
    __int128 big = (__int128)1 << 70;
    struct Small sm = {3, 4};

    long f(void) { return p.a + p.b + p.c + k; }
    void bump(void) { p.a += 100; arr[1] += 10; sm.x += 1; }
    int addr_ok(void) { return &p != 0; }
    long via_arg(void) { return take_p(p); }
    struct P copy_out(void) { return p; }
    int arr_sum(void) { int s = 0; for (int i = 0; i < 4; i++) s += arr[i]; return s; }
    double zr(void) { return creal(z) + cimag(z); }
    long big_hi(void) { return (long)(big >> 64); }
    long outer(void) {
        long inner(void) { return p.b + arr[2]; }
        return inner();
    }
    long (*fp)(void) = f;

    printf("%ld\n", f());          /* 65 */
    p.a = 100;
    printf("%ld\n", f());          /* 155 */
    printf("%ld\n", fp());         /* trampoline sees mutation: 155 */
    bump();
    printf("%ld %d %d\n", p.a, arr[1], sm.x);  /* 200 12 4 */
    printf("%d\n", addr_ok());
    printf("%ld\n", via_arg());    /* 250 */
    struct P q = copy_out();
    printf("%ld %ld %ld\n", q.a, q.b, q.c);
    struct P r;
    long assign_in(void) { r = p; return r.c; }
    long ai = assign_in();
    printf("%ld %ld\n", ai, r.a);
    printf("%d %g %ld %ld\n", arr_sum(), zr(), big_hi(), outer());
    return 0;
}
