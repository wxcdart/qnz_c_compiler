/* Sprint 1584: __builtin_ms_va_start/end/copy and __builtin_ms_va_list.
 * The Win64 va_list is a char* cursor over the homed shadow space plus
 * stack arguments, one 8-byte slot per argument. Before this sprint the
 * builtins were undefined references (JIT) or bogus msvcrt imports (PE). */
#include <stdio.h>

#define MS __attribute__((ms_abi, noinline))

MS static int isum(int n, ...) {
    __builtin_ms_va_list ap;
    __builtin_ms_va_start(ap, n);
    __builtin_ms_va_list cp;
    __builtin_ms_va_copy(cp, ap);
    int s = 0;
    for (int i = 0; i < n; i++) { s += *(int *)cp; cp += 8; }
    __builtin_ms_va_end(ap);
    return s;
}

MS static double dsum(int n, ...) {
    __builtin_ms_va_list ap;
    __builtin_ms_va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++) { s += *(double *)ap; ap += 8; }
    __builtin_ms_va_end(ap);
    return s;
}

/* Four named parameters: every variadic argument is a stack slot. */
MS static long long many(int a, int b, int c, int d, ...) {
    __builtin_ms_va_list ap;
    __builtin_ms_va_start(ap, d);
    long long s = a + b + c + d;
    for (int i = 0; i < 6; i++) { s += *(long long *)ap; ap += 8; }
    __builtin_ms_va_end(ap);
    return s;
}

struct Big { long long x, y, z; };

/* Hidden sret pointer plus one named parameter precede the cursor. */
MS static struct Big mk(int n, ...) {
    __builtin_ms_va_list ap;
    __builtin_ms_va_start(ap, n);
    struct Big r = {0, 0, 0};
    for (int i = 0; i < n; i++) {
        struct Big *p = *(struct Big **)ap;
        ap += 8;
        r.x += p->x; r.y += p->y; r.z += p->z;
    }
    __builtin_ms_va_end(ap);
    return r;
}

int main(void) {
    int bad = 0;
    if (isum(5, 1, 2, 3, 4, 5) != 15) bad |= 1;
    if (dsum(4, 1.5, 2.5, 3.0, 4.0) != 11.0) bad |= 2;
    if (dsum(7, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0) != 28.0) bad |= 4;
    if (many(1, 2, 3, 4, 10LL, 20LL, 30LL, 40LL, 50LL, 60LL) != 220) bad |= 8;
    struct Big b1 = {1, 2, 3}, b2 = {10, 20, 30};
    struct Big r = mk(2, &b1, &b2);
    if (r.x != 11 || r.y != 22 || r.z != 33) bad |= 16;
    if (bad) printf("ms_va_start_test bad=%d\n", bad);
    return bad;
}
