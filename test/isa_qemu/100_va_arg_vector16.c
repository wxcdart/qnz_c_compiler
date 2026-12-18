/* Sprint 717: 16-byte vector va_arg on every ISA. AArch64/RISC-V64
 * marshal the value as two GP chunks (the named-vector convention);
 * va_arg must materialize both chunks -- including the register/stack
 * straddle and the all-stack shapes -- and leave the stream positioned
 * for the following argument. Named 16-byte vector parameters must be
 * counted by va_start in their real stream (XMM on x86-64 SysV, two GP
 * chunks on AArch64/RISC-V64, hidden pointer on the 32-bit targets). */
#include <stdarg.h>

typedef int v4si __attribute__((vector_size(16)));
typedef double v2df __attribute__((vector_size(16)));

static int vec_ok(v4si v) {
    return v[0] == 11 && v[1] == -2222 && v[2] == 333333 && v[3] == -4;
}

int read_vector(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int prefix_ok = 1;
    for (int i = 0; i < n; i++) prefix_ok &= va_arg(ap, int) == i + 1;
    v4si v = va_arg(ap, v4si);
    int tail = va_arg(ap, int);
    va_end(ap);
    return prefix_ok && vec_ok(v) && tail == 63;
}

int read_two_vectors(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int prefix_ok = 1;
    for (int i = 0; i < n; i++) prefix_ok &= va_arg(ap, int) == i + 1;
    v4si v = va_arg(ap, v4si);
    v4si w = va_arg(ap, v4si);
    int tail = va_arg(ap, int);
    va_end(ap);
    return prefix_ok && vec_ok(v) &&
           w[0] == -5 && w[1] == 66 && w[2] == -777 && w[3] == 8888 &&
           tail == 64;
}

int read_double_vector(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int prefix_ok = 1;
    for (int i = 0; i < n; i++) prefix_ok &= va_arg(ap, int) == i + 1;
    v2df v = va_arg(ap, v2df);
    int tail = va_arg(ap, int);
    va_end(ap);
    return prefix_ok && v[0] == 1.5 && v[1] == -2.25 && tail == 65;
}

int named_vector(v4si named, int n, ...) {
    va_list ap;
    va_start(ap, n);
    int prefix_ok = 1;
    for (int i = 0; i < n; i++) prefix_ok &= va_arg(ap, int) == i + 1;
    v4si v = va_arg(ap, v4si);
    int tail = va_arg(ap, int);
    va_end(ap);
    return prefix_ok && vec_ok(named) &&
           v[0] == -5 && v[1] == 66 && v[2] == -777 && v[3] == 8888 &&
           tail == 66;
}

int named_vector_late(int a, int b, int c, int d, int e, int f,
                      v4si named, int n, ...) {
    va_list ap;
    va_start(ap, n);
    v4si v = va_arg(ap, v4si);
    int tail = va_arg(ap, int);
    va_end(ap);
    return a + b + c + d + e + f == 21 && n == 7 &&
           vec_ok(named) &&
           v[0] == -5 && v[1] == 66 && v[2] == -777 && v[3] == 8888 &&
           tail == 67;
}

int main(void) {
    v4si v = {11, -2222, 333333, -4};
    v4si w = {-5, 66, -777, 8888};
    v2df dv = {1.5, -2.25};
    if (!read_vector(0, v, 63)) return 1;
    if (!read_vector(2, 1, 2, v, 63)) return 2;
    if (!read_vector(5, 1, 2, 3, 4, 5, v, 63)) return 3;
    if (!read_vector(6, 1, 2, 3, 4, 5, 6, v, 63)) return 4;
    if (!read_vector(7, 1, 2, 3, 4, 5, 6, 7, v, 63)) return 5;
    if (!read_vector(9, 1, 2, 3, 4, 5, 6, 7, 8, 9, v, 63)) return 6;
    if (!read_two_vectors(0, v, w, 64)) return 7;
    if (!read_two_vectors(4, 1, 2, 3, 4, v, w, 64)) return 8;
    if (!read_two_vectors(8, 1, 2, 3, 4, 5, 6, 7, 8, v, w, 64)) return 9;
    if (!read_double_vector(0, dv, 65)) return 10;
    if (!read_double_vector(6, 1, 2, 3, 4, 5, 6, dv, 65)) return 11;
    if (!named_vector(v, 0, w, 66)) return 12;
    if (!named_vector(v, 3, 1, 2, 3, w, 66)) return 13;
    if (!named_vector_late(1, 2, 3, 4, 5, 6, v, 7, w, 67)) return 14;
    return 0;
}
