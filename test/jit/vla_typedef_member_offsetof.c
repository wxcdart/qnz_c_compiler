/* Sprint 1440: variably-modified typedef struct members (c-torture
 * execute/pr41935 shape) and offsetof/sizeof/member access after a
 * VLA member.
 *
 * A member whose specifier type is a VM typedef (`typedef int T[n];
 * struct S { int a; T b[n]; };`) was laid out as one element at
 * alignment 8: offsetof(b) was 8 not 4, sizeof(struct S) 32 not 104
 * at n=5, and pr41935 aborted at every -O level in AOT and JIT.
 * Siblings pinned here: fixed outer bound, no outer bound, comma
 * declarators, nested VM typedefs, capture timing (bound evaluated at
 * the typedef, not the struct definition), offsetof and member
 * store/read after a plain or VM VLA member, and sizeof(s.b).
 *
 * Compiled with zerocc (AOT O0-O3 + JIT) and host gcc (gnu17);
 * expected exit code 0. */
#include <stddef.h>
#include <stdio.h>

static long pr41935_shape(int n, int i, int j)
{
    typedef int T[n];
    struct S { int a; T b[n]; };
    return (long)__builtin_offsetof(struct S, b[i][j]);
}

static int layout_cases(int n)
{
    typedef int T[n];
    struct VV { int a; T b[n]; };
    struct VF { int a; T b[5]; };
    struct V1 { int a; T b; };
    struct VC { int a; T b, c; };
    if (offsetof(struct VV, b) != 4) return 1;
    if (_Alignof(struct VV) != 4) return 2;
    if (sizeof(struct VV) != 4 + (size_t)n * n * sizeof(int)) return 3;
    if (sizeof(struct VF) != 4 + 5 * (size_t)n * sizeof(int)) return 4;
    if (sizeof(struct V1) != 4 + (size_t)n * sizeof(int)) return 5;
    if (sizeof(struct VC) != 4 + 2 * (size_t)n * sizeof(int)) return 6;
    if (_Alignof(T) != _Alignof(int)) return 7;
    if (sizeof(T) != (size_t)n * sizeof(int)) return 8;
    return 0;
}

static int capture_timing(int n)
{
    typedef int T[n];
    n++;
    struct S { int a; T b; };
    /* Bound captured at the typedef: sizeof uses the pre-increment n. */
    return sizeof(struct S) == 4 + (size_t)(n - 1) * sizeof(int) ? 0 : 1;
}

static int after_vla_member(int n)
{
    struct P { int a; int b[n]; int c; };
    typedef int T[n];
    struct V { int a; T b[n]; int c; };
    struct P p;
    struct V v;
    if (offsetof(struct P, c) != 4 + (size_t)n * sizeof(int)) return 1;
    if (offsetof(struct V, c) != 4 + (size_t)n * n * sizeof(int)) return 2;
    p.a = 1;
    p.c = 42;
    if (p.a + p.c != 43) return 3;
    if (sizeof(p.b) != (size_t)n * sizeof(int)) return 4;
    v.a = 2;
    v.c = 40;
    v.c += 2;
    if (v.a + v.c != 44) return 5;
    if (sizeof(v.b) != (size_t)n * n * sizeof(int)) return 6;
    if (sizeof(v) != 4 + (size_t)n * n * sizeof(int) + 4) return 7;
    return 0;
}

static int nested_typedef(int n)
{
    typedef int T[n];
    typedef T U[5];
    struct S { int a; U b; };
    return sizeof(struct S) == 4 + 5 * (size_t)n * sizeof(int) ? 0 : 1;
}

int main(void)
{
    if (pr41935_shape(5, 2, 3) != 56) return 10;
    if (pr41935_shape(5, 5, 5) != 124) return 11;
    if (layout_cases(5) != 0) return 20;
    if (layout_cases(3) != 0) return 21;
    if (capture_timing(5) != 0) return 30;
    if (after_vla_member(5) != 0) return 40;
    if (after_vla_member(3) != 0) return 41;
    if (nested_typedef(5) != 0) return 50;
    printf("vla_typedef_member_offsetof ok\n");
    return 0;
}
