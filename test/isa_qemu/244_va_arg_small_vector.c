/* va_arg of a vector under 8 bytes read the value and then used it as an
 * address (Sprint 1470). */
#include <stdarg.h>
#include <stdio.h>

typedef char __attribute__((vector_size(4))) V4qi;
typedef short __attribute__((vector_size(4))) V2hi;
typedef char __attribute__((vector_size(2))) V2qi;

static int take(int n, ...) {
    va_list ap;
    va_start(ap, n);
    V4qi a = va_arg(ap, V4qi);
    V2hi b = va_arg(ap, V2hi);
    V2qi c = va_arg(ap, V2qi);
    int w = va_arg(ap, int);
    V4qi d = va_arg(ap, V4qi);
    va_end(ap);
    printf("%d %d %d %d %d %d %d %d %d %d\n", a[0], a[3], b[0], b[1], c[0], c[1], w,
           d[0], d[1], d[3]);
    return 0;
}

int main(void) {
    V4qi a = {1, 2, 3, 4}, d = {11, 12, 13, 14};
    V2hi b = {500, -600};
    V2qi c = {7, -8};
    return take(5, a, b, c, 9, d) + take(5, a, b, c, 9, d);
}
