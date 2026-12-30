/* Sprint 1421: 16-byte-aligned arguments past the GP registers, named and
 * variadic, start on a 16-byte stack slot. */
#include <stdarg.h>
#include <stdio.h>

#if __SIZEOF_POINTER__ < 8 /* no __int128 */
int main(void) { return 0; }
#else
typedef int __attribute__((vector_size(16))) V4;
struct A { long x, y; } __attribute__((aligned(16)));

static int fixed(long p0, long p1, long p2, long p3, long p4, long p5, long p6, long p7,
                 long s, __int128 a, long z, V4 v, long w, struct A r) {
    return (int)(p7 + s + (long)a * 10 + z * 100 + v[3] * 1000 + w * 10000 + r.y * 100000);
}

static int split(long p0, long p1, long p2, long p3, long p4, long p5,
                 __int128 a, long z, __int128 b) {
    return (int)((long)a + z * 10 + (long)b * 100);
}

static int var(long p0, long p1, long p2, long p3, long p4, int n, ...) {
    va_list ap;
    va_start(ap, n);
    V4 a = va_arg(ap, V4);
    long z = va_arg(ap, long);
    V4 b = va_arg(ap, V4);
    va_end(ap);
    return (int)(a[0] + a[3] * 10 + z * 100 + b[1] * 1000 + b[2] * 10000);
}

int main(void) {
    V4 v = {1, 2, 3, 4}, u = {5, 6, 7, 8};
    struct A r = {1, 2};
    printf("%d\n", fixed(0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, v, 5, r));
    printf("%d\n", split(0, 0, 0, 0, 0, 0, 1, 2, 3));
    printf("%d\n", var(0, 0, 0, 0, 0, 3, v, 9L, u));
    return 0;
}
#endif
