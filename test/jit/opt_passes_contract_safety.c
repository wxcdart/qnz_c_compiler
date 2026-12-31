/* Sprint 1500: Joint 14 phase-2 optimizer contract regressions covering
 * SLP aliasing/intervening-store/broadcast safety, GVN/PRE/imm64 safety,
 * loop_delete multi-exit & partial-slot safety, loop_unswitch safety, and
 * branchless volatile/type safety. */
#include <stdio.h>
#include <stdint.h>

struct Vec4i { int x, y, z, w; };
struct Vec2d { double x, y; };

__attribute__((noinline))
static void slp_arr4i_add(int *dst, const int *a, const int *b) {
    dst[0] = a[0] + b[0];
    dst[1] = a[1] + b[1];
    dst[2] = a[2] + b[2];
    dst[3] = a[3] + b[3];
}

__attribute__((noinline))
static void slp_vec4i_intervening_byte(struct Vec4i *dst, struct Vec4i *a,
                                       const struct Vec4i *b, unsigned char *p) {
    dst->x = a->x + b->x;
    *p = 0x7f;
    dst->y = a->y + b->y;
    dst->z = a->z + b->z;
    dst->w = a->w + b->w;
}

__attribute__((noinline))
static void slp_vec4i_inplace(struct Vec4i *a, const struct Vec4i *b) {
    a->x = a->x + b->x;
    a->y = a->y + b->y;
    a->z = a->z + b->z;
    a->w = a->w + b->w;
}

__attribute__((noinline))
static void slp_vec4i_broadcast_const(struct Vec4i *dst, const struct Vec4i *a, int k) {
    dst->x = a->x + k;
    dst->y = a->y + k;
    dst->z = a->z + k;
    dst->w = a->w + k;
}

__attribute__((noinline))
static uint64_t gvn_imm64_pair(uint64_t x) {
    uint64_t a = 0x10000ULL;
    uint64_t b = 0x20000ULL;
    uint64_t c = 0x100000001ULL;
    uint64_t d = 0x200000001ULL;
    return ((x + a) ^ (x + b)) + (c + d);
}

__attribute__((noinline))
static long gvn_pre_merge(long cond, long a, long b) {
    long u = a + 1;
    long v = b + 2;
    long x = 0;
    if (cond) {
        x = u * v;
    } else {
        x = 7;
    }
    long k1 = x + 100;
    long k2 = k1 * 3;
    long y = u * v;
    return k2 * 10 + y;
}

__attribute__((noinline))
static int gvn_restrict_local(int flag) {
    int x = 5;
    int *restrict p = &x;
    int a = x;
    *p = 42;
    int b = x;
    return a * 100 + b + flag;
}

__attribute__((noinline))
static uint64_t gvn_fp_store_invalidates_int_load(double init, double next) {
    union { double d; uint64_t u; } box;
    box.d = init;
    uint64_t before = box.u;
    box.d = next;
    uint64_t after = box.u;
    return before ^ after;
}

__attribute__((noinline))
static int gvn_mov_mem_invalidates_deref(int v) {
    int x = v;
    int *p = &x;
    int a = *p;
    x = v + 17;
    int b = *p;
    return a * 100 + b;
}

__attribute__((noinline))
static int loop_delete_multi_exit(int n) {
    int res = 11;
    for (int i = 0; i < n; i++) {
        if (i == 5) goto hit;
    }
    return res;
hit:
    return 22;
}

struct Pair32 { uint32_t lo, hi; };

__attribute__((noinline))
static uint64_t loop_delete_partial_slot(int n) {
    struct Pair32 p = {7, 0};
    for (int i = 0; i < n; i++) {
        p.hi = (uint32_t)(i + 1);
    }
    return ((uint64_t)p.hi << 32) | p.lo;
}

__attribute__((noinline))
static int unswitch_zero_trip(int *p, int n) {
    int s = 0;
    for (int i = 0; i < n; i++) {
        if (*p > 0) s += i;
        else s -= i;
    }
    return s;
}

__attribute__((noinline))
static int branchless_volatile_arm(int c) {
    volatile int a = 10;
    volatile int b = 20;
    return c ? a : b;
}

int main(void) {
    int fails = 0;

    /* 1. SLP overlapping 4-int add (must preserve sequential order) */
    {
        int buf[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        int b[4] = {10, 10, 10, 10};
        slp_arr4i_add(buf + 1, buf, b);
        if (buf[0] != 1 || buf[1] != 11 || buf[2] != 21 || buf[3] != 31 || buf[4] != 41)
            fails++;
    }

    /* 2. SLP intervening byte store modifying a->z */
    {
        struct Vec4i a = {1, 2, 3, 4}, b = {10, 20, 30, 40}, d = {0};
        slp_vec4i_intervening_byte(&d, &a, &b, (unsigned char *)&a.z);
        if (d.x != 11 || d.y != 22 || d.z != 157 || d.w != 44) fails++;
    }

    /* 3. SLP in-place and scalar broadcast */
    {
        struct Vec4i a = {1, 2, 3, 4}, b = {10, 20, 30, 40}, d = {0};
        slp_vec4i_inplace(&a, &b);
        if (a.x != 11 || a.y != 22 || a.z != 33 || a.w != 44) fails++;
        slp_vec4i_broadcast_const(&d, &a, 100);
        if (d.x != 111 || d.y != 122 || d.z != 133 || d.w != 144) fails++;
    }

    /* 4. GVN imm64, PRE merge, restrict local, FP store & OP_MOV_MEM invalidation */
    if (gvn_imm64_pair(5) != 0x300030002ULL) fails++;
    if (gvn_pre_merge(1, 3, 4) != 3744 || gvn_pre_merge(0, 3, 4) != 3234) fails++;
    if (gvn_restrict_local(1) != 543) fails++;
    if (gvn_fp_store_invalidates_int_load(1.0, 2.0) != (0x3ff0000000000000ULL ^ 0x4000000000000000ULL)) fails++;
    if (gvn_mov_mem_invalidates_deref(5) != 522) fails++;

    /* 5. Loop delete multi-exit and partial-slot escape */
    if (loop_delete_multi_exit(3) != 11 || loop_delete_multi_exit(10) != 22) fails++;
    if (loop_delete_partial_slot(5) != 0x0000000500000007ULL) fails++;

    /* 6. Unswitch zero-trip NULL guard & branchless volatile */
    if (unswitch_zero_trip((int *)0, 0) != 0) fails++;
    if (branchless_volatile_arm(1) != 10 || branchless_volatile_arm(0) != 20) fails++;

    if (fails) {
        printf("FAIL opt_passes_contract_safety: %d mismatches\n", fails);
        return 1;
    }
    printf("PASS opt_passes_contract_safety\n");
    return 0;
}
