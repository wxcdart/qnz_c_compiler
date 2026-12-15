/* Sprint 577: check both words and the following argument in register and stack paths. */
/* isa-skip: aarch64 riscv64 */
#include <stdarg.h>

typedef int v2si __attribute__((vector_size(8)));
#if defined(__x86_64__)
typedef double v1df __attribute__((vector_size(8)));
#endif

int read_vector(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int prefix_ok = 1;
    for (int i = 0; i < n; i++) prefix_ok &= va_arg(ap, int) == i + 1;
    v2si v = va_arg(ap, v2si);
    int tail = va_arg(ap, int);
    va_end(ap);
    return prefix_ok && v[0] == 11 && v[1] == -2222 && tail == 63;
}

#if defined(__x86_64__)
int read_xmm_overflow(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int prefix_ok = 1;
    for (int i = 0; i < n; i++) prefix_ok &= va_arg(ap, double) == (double)i + 0.5;
    v2si v = va_arg(ap, v2si);
    v1df w = va_arg(ap, v1df);
    int tail = va_arg(ap, int);
    va_end(ap);
    return prefix_ok && v[0] == 11 && v[1] == -2222 && w[0] == 23.5 && tail == 63;
}
#endif

int main(void) {
    v2si v = {11, -2222};
    if (!read_vector(0, v, 63)) return 1;
    if (!read_vector(2, 1, 2, v, 63)) return 2;
    if (!read_vector(6, 1, 2, 3, 4, 5, 6, v, 63)) return 3;
    if (!read_vector(9, 1, 2, 3, 4, 5, 6, 7, 8, 9, v, 63)) return 4;
#if defined(__x86_64__)
    v1df w = {23.5};
    if (!read_xmm_overflow(0, v, w, 63)) return 5;
    if (!read_xmm_overflow(8, 0.5, 1.5, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5, v, w, 63)) return 6;
#endif
    return 0;
}
