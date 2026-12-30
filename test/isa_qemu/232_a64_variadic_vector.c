/* Sprint 1415: variadic 8- and 16-byte vectors, from objects and call results,
 * in SIMD registers and past them on the stack. */
#include <stdarg.h>
#include <stdio.h>

typedef float __attribute__((vector_size(16))) V4f;
typedef int __attribute__((vector_size(8))) V2i;

static V4f mk4(int s) { return (V4f){(float)s, (float)(s + 1), (float)(s + 2), (float)(s + 3)}; }
static V2i mk2(int s) { return (V2i){s, s + 1}; }

int show(int n, ...) {
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        V4f a = va_arg(ap, V4f);
        long z = va_arg(ap, long);
        V2i b = va_arg(ap, V2i);
        double d = va_arg(ap, double);
        printf("%g %g %g %g %ld %d %d %g\n", a[0], a[1], a[2], a[3], z, b[0], b[1], d);
    }
    va_end(ap);
    return n;
}

int main(void) {
    V4f v = mk4(1);
    V2i w = mk2(5);
    show(1, v, 7L, w, 2.5);
    show(1, mk4(40), 8L, mk2(9), 3.5);
    show(5, mk4(10), 1L, mk2(11), 1.0, v, 2L, w, 2.0, mk4(20), 3L, mk2(21), 3.0,
         v, 4L, w, 4.0, mk4(30), 5L, mk2(31), 5.0);
    return 0;
}
