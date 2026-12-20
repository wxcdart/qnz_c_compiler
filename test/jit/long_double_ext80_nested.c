/* Sprint 868: a captured callback must leave ext80 arguments on the stack
 * when inserting its hidden GP capture pointer. The pointer makes the
 * sixth integer argument spill and moves the following x87 arguments. */
#if defined(__x86_64__) && !defined(_WIN32)
struct pair { long double a, b; };
typedef long double (*callback)(int, int, int, int, int, int, struct pair, _Complex long double);

static __attribute__((noinline)) long double consume(callback f) {
    _Complex long double z;
    __real__ z = 0x1p-16445L;
    __imag__ z = -0x1p3000L;
    return f(1, 2, 3, 4, 5, 6, (struct pair){0x1p3000L, 0x1p-16445L}, z);
}

int main(void) {
    volatile long double capture = 1.0L + 0x1p-24L + 0x1p-54L;
    long double inner(int a, int b, int c, int d, int e, int f, struct pair p,
                      _Complex long double z) {
        if (a + b + c + d + e + f != 21 || p.a != 0x1p3000L || p.b != 0x1p-16445L ||
            __real__ z != 0x1p-16445L || __imag__ z != -0x1p3000L) return 0.0L;
        return capture;
    }
    return consume(inner) != capture;
}
#else
int main(void) { return 0; }
#endif
