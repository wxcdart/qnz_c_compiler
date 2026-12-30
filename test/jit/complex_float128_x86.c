/* Sprint 1430: _Complex _Float128 / _Complex __float128 on x86-64.
 * Two binary128 parts, 32 bytes, align 16. Objects, members, arrays,
 * dereferences, arithmetic, conversions, __real__/__imag__,
 * initializers and assignment stay in binary128 (the 2^-70 checks
 * fail under a double model). Parameter/return/variadic placement is
 * excluded ABI work and is diagnosed, so no such shape appears here.
 * Self-checking: exit code 0 on success. */
#include <stddef.h>

#if defined(__x86_64__) || defined(__aarch64__) || defined(__riscv)
typedef _Complex _Float128 cq;
cq g = 1.5Q + 2.25Qi;
cq garr[2] = {8.0Q + 9.0Qi, {7.0Q}};
struct S { char c; cq z; int n; };
struct S gs = {'x', 3.0Q + 4.0Qi, 7};
union U { cq z; double d[4]; };

int main(void) {
    if (sizeof(cq) != 32 || _Alignof(cq) != 16) return 1;
    if (sizeof(struct S) != 64 || offsetof(struct S, z) != 16) return 2;
    if (sizeof(union U) != 32) return 3;
    if (__real__ g != 1.5Q || __imag__ g != 2.25Q) return 4;
    if (__imag__ garr[0] != 9.0Q || __real__ garr[1] != 7.0Q) return 5;
    if (gs.c != 'x' || __imag__ gs.z != 4.0Q || gs.n != 7) return 6;

    cq a = 3.0Q + 4.0Qi, b = 1.0Q - 2.0Qi;
    cq s = a + b, d = a - b, m = a * b, q = a / b, n = -a, cj = ~a;
    if (__real__ s != 4.0Q || __imag__ s != 2.0Q) return 7;
    if (__real__ d != 2.0Q || __imag__ d != 6.0Q) return 8;
    if (__real__ m != 11.0Q || __imag__ m != -2.0Q) return 9;
    if (__real__ q != -1.0Q || __imag__ q != 2.0Q) return 10;
    if (__real__ n != -3.0Q || __imag__ n != -4.0Q) return 11;
    if (__real__ cj != 3.0Q || __imag__ cj != -4.0Q) return 12;
    if (!(a == a) || !(a != b) || !a || (cq)0) return 13;

    cq prec = 1.0Q + 0x1p-70Qi;
    prec += 0x1p-70Q;
    prec *= 2.0Q;
    if (__real__ prec != 2.0Q + 0x1p-69Q) return 14;
    if (__imag__ prec != 0x1p-69Q) return 15;

    struct S st = {'y', {5.0Q}, 9};
    cq arr[2] = {{7.0Q}, 8.0Q + 9.0Qi};
    cq *p = &arr[1];
    *p += 1.0Q;
    if (st.c != 'y' || __real__ st.z != 5.0Q || st.n != 9) return 16;
    if (__real__ arr[0] != 7.0Q || __real__ arr[1] != 9.0Q ||
        __imag__ arr[1] != 9.0Q) return 17;

    _Complex double cd = a;
    cq back = cd;
    _Complex long double cl = a;
    cq back2 = cl;
    if (__real__ cd != 3.0 || __imag__ cd != 4.0) return 18;
    if (__real__ back != 3.0Q || __imag__ back != 4.0Q) return 19;
    if (__real__ cl != 3.0L || __imag__ cl != 4.0L) return 20;
    if (__real__ back2 != 3.0Q || __imag__ back2 != 4.0Q) return 21;

    cq t = 1 ? a : b, u = 0 ? a : b;
    if (__real__ t != 3.0Q || __imag__ u != -2.0Q) return 22;

    __real__ a += 0x1p-70Q;
    __imag__ a *= 2.0Q;
    if (__real__ a != 3.0Q + 0x1p-70Q || __imag__ a != 8.0Q) return 23;

    cq bc = __builtin_complex(3.0Q, 4.0Q);
    if (__real__ bc != 3.0Q || __imag__ bc != 4.0Q) return 24;
    if (__builtin_creal(bc) != 3.0Q || __builtin_cimag(bc) != 4.0Q) return 25;
    cq conj = __builtin_conj(bc);
    if (__real__ conj != 3.0Q || __imag__ conj != -4.0Q) return 26;

    double dd = 0;
    dd += bc;
    if (dd != 3.0 || (int)bc != 3 || !(_Bool)bc) return 27;

    static cq sl = 1.5Q + 2.25Qi;
    if (__real__ sl != 1.5Q || __imag__ sl != 2.25Q) return 28;
    cq brace = {2.5Q};
    cq scalar = 2.5;
    if (__real__ brace != 2.5Q || __imag__ brace != 0.0Q) return 29;
    if (__real__ scalar != 2.5Q || __imag__ scalar != 0.0Q) return 30;
    return 0;
}
#else
int main(void) { return 0; }
#endif
