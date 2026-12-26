/* Sprint 1319: a compound literal of a record that x86-64 keeps in memory
 * (long double or misaligned members) is an object. Passed as an argument it
 * used to hand over its first word where an address was expected. */
typedef struct { long double x; } Ld;
typedef union { long double x; long l; } Lu;
typedef struct __attribute__((packed)) { char c; double d; } Pk;

__attribute__((noinline)) static long f(Ld v, long z) { return (long)v.x * 100 + z; }
__attribute__((noinline)) static long u(Lu v, long z) { return (long)v.x * 100 + z; }
__attribute__((noinline)) static long p(Pk v, long z) { return (v.c * 10 + (long)v.d) * 100 + z; }
__attribute__((noinline)) static long late(long a, long b, long c, long d, long e, long g, Ld v, long z) {
    return (long)v.x * 100 + z + a + b + c + d + e + g;
}
static long var(long n, ...) {
    __builtin_va_list ap;
    __builtin_va_start(ap, n);
    Ld v = __builtin_va_arg(ap, Ld);
    long z = __builtin_va_arg(ap, long);
    __builtin_va_end(ap);
    return (long)v.x * 100 + z;
}

int main(void) {
    volatile int one = 1;
    Ld g = {5}, c;
    long (*fp)(Ld, long) = f;

    if (f((Ld){3}, 9) != 309 || fp((Ld){3}, 9) != 309) return 1;
    if (late(1, 2, 3, 4, 5, 6, (Ld){3}, 9) != 330) return 2;
    if (var(1, (Ld){3}, 9L) != 309) return 3;
    if (u((Lu){3}, 9) != 309) return 4;
    if (p((Pk){1, 2}, 9) != 1209) return 5;
    if (f(one ? (Ld){3} : g, 9) != 309 || f(one - 1 ? (Ld){3} : g, 9) != 509) return 6;
    if (f((one++, (Ld){3}), 9) != 309) return 7;
    c = (Ld){6};
    if ((long)c.x != 6 || f((c = (Ld){7}), 9) != 709) return 8;
    if (f(({ (Ld){3}; }), 9) != 309) return 9;
    if ((long)((Ld){4}).x != 4) return 10;
    return 0;
}
