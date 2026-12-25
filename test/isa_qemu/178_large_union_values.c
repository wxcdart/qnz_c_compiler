/* Sprint 1281: unions too large for registers travel in memory, as structs do. */
#include <stdarg.h>
union Fwd;
union Fwd make_fwd(int k);
union U12 { int i[3]; char c; };
union U16 { long long q[2]; int i; };
union U24 { long long q[3]; char c; };
union U40 { char c[40]; int i; };
union UD { double d[3]; float f; };
union US { struct { long long a, b, c; } s; int i; };
union Fwd { long long q[3]; };

#define ROUND(T) \
static void fill_##T(union T *p, int k) { \
    for (unsigned i = 0; i < sizeof *p; i++) ((unsigned char *)p)[i] = (unsigned char)(k + i); } \
static int bad_##T(const union T *p, int k) { \
    for (unsigned i = 0; i < sizeof *p; i++) \
        if (((const unsigned char *)p)[i] != (unsigned char)(k + i)) return 1; \
    return 0; } \
__attribute__((noinline)) union T mk_##T(int k) { union T u; fill_##T(&u, k); return u; } \
__attribute__((noinline)) int take_##T(int a, union T u, int k) { \
    int r = bad_##T(&u, k); ((unsigned char *)&u)[0] ^= 1; return r || a != 5; } \
static int round_##T(void) { \
    union T (*fp)(int) = mk_##T; \
    union T a = mk_##T(3), b; \
    b = fp(9); \
    if (bad_##T(&a, 3) || bad_##T(&b, 9)) return 1; \
    if (take_##T(5, a, 3) || take_##T(5, mk_##T(7), 7)) return 2; \
    if (bad_##T(&a, 3)) return 3; \
    return 0; }

ROUND(U12)
ROUND(U16)
ROUND(U24)
ROUND(U40)
ROUND(UD)
ROUND(US)

union Fwd make_fwd(int k) { union Fwd u = { { k, k + 1, k + 2 } }; return u; }

static long long sum_var(int n, ...) {
    va_list ap; long long s = 0;
    va_start(ap, n);
    for (int i = 0; i < n; i++) { union U24 u = va_arg(ap, union U24); s += u.q[0] + u.q[2]; }
    va_end(ap);
    return s;
}

int main(void) {
    int r;
    if ((r = round_U12())) return 10 + r;
    if ((r = round_U16())) return 20 + r;
    if ((r = round_U24())) return 30 + r;
    if ((r = round_U40())) return 40 + r;
    if ((r = round_UD())) return 50 + r;
    if ((r = round_US())) return 60 + r;
    if (make_fwd(4).q[2] != 6) return 70;
    union U24 x = { { 1, 2, 3 } }, y = { { 10, 20, 30 } };
    if (sum_var(2, x, y) != 44) return 71;
    return 0;
}
