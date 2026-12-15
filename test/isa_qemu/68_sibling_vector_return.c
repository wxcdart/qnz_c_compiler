#include <stdio.h>
/* Sprint 569 (found by the Sprint 567 NEON tranche): a nested inline
 * returning a 64-bit vector miscompiled at -O1+ on aarch64. The sibling
 * tail-call path accepted vector returns/params, but lower_expr
 * materializes an aggregate call result into a stack buffer whose
 * address clobbers the return register the sibling epilogue trusts
 * (aarch64/riscv have no tail-jump emitter, so the call stays plain).
 * Sibling calls with vector/complex/struct/union returns or
 * vector/complex params are now refused and take the normal return. */
typedef int v2si __attribute__((vector_size(8)));
typedef int v4si __attribute__((vector_size(16)));

static inline v2si inner2(int x) {
    v2si r;
    for (int i = 0; i < 2; i++) r[i] = x * 3 + i;
    return r;
}
static v2si outer2(int x) { return inner2(x); }

static inline v4si inner4(int x) {
    v4si r;
    for (int i = 0; i < 4; i++) r[i] = x + i;
    return r;
}
static v4si outer4(int x) { return inner4(x); }

#if __SIZEOF_POINTER__ == 8
static inline v2si innerp(v2si a) {
    v2si r;
    for (int i = 0; i < 2; i++) r[i] = a[i] * 3 + 1;
    return r;
}
static v2si outerp(v2si a) { return innerp(a); }
static long sump(v2si a) { return a[0] + a[1]; }
static long sum_outer(v2si a) { return sump(a); }
#endif

struct S8 { int a, b; };
static struct S8 inner_s8(struct S8 s) { s.a += 1; s.b += 2; return s; }
static struct S8 outer_s8(struct S8 s) { return inner_s8(s); }

static long inner_l(long x) { return x + 1; }
static long outer_l(long x) { return inner_l(x); }

int main(void) {
    int bad = 0;
    v4si b = outer4(10);
    printf("%d %d %d %d | %ld\n", b[0], b[1], b[2], b[3], outer_l(41));
    bad |= !(b[0] == 10 && b[1] == 11 && b[2] == 12 && b[3] == 13);
    bad |= !(outer_l(41) == 42);
#if __SIZEOF_POINTER__ == 8
    /* 64-bit vector/struct returns are broken at -O0 on the 32-bit
     * targets independent of sibling calls (parked 32-bit work). */
    v2si a = outer2(5);
    struct S8 s = outer_s8((struct S8){1, 2});
    printf("%d %d | %d %d\n", a[0], a[1], s.a, s.b);
    bad |= !(a[0] == 15 && a[1] == 16);
    bad |= !(s.a == 2 && s.b == 4);
#endif
#if __SIZEOF_POINTER__ == 8
    v2si p = outerp((v2si){5, -7});
    printf("%d %d | %ld\n", p[0], p[1], sum_outer((v2si){30, 12}));
    bad |= !(p[0] == 16 && p[1] == -20 && sum_outer((v2si){30, 12}) == 42);
#endif
    printf(bad ? "BAD\n" : "all ok\n");
    return bad;
}
