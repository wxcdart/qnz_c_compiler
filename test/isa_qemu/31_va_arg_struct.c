/* Sprint 451: va_arg of a struct/union on the 32-bit targets
 * (aarch32/riscv32) returned garbage. The caller passes aggregates
 * of 5-8 bytes as two word slots and anything larger by hidden
 * pointer (zero_cc_abi_agg_ref_threshold is 8 there), but the
 * 32-bit va_arg lowering only knew 4-byte scalars and 8-byte
 * scalars: an 8-byte struct took the even-pair scalar path (wrong
 * alignment, value delivered in a register pair the consumer does
 * not read), and 5-7/9-16-byte structs took the 4-byte path (one
 * word consumed, the rest of the argument left in the stream).
 * Shapes below cover 1/5/8/12/16/20-byte structs, a union, structs
 * after scalar arguments, arguments spilling past the register
 * save area, va_copy, and decl-init / assignment / member /
 * pass-through consumers. Output is identical on all five ISAs. */
#include <stdio.h>
#include <stdarg.h>

struct S1 { char c; };
struct S5 { char c[5]; };
struct S8 { int a, b; };
struct S12 { int a, b, c; };
struct SDI { double d; int i; };
struct S16 { int a, b, c, d; };
struct S20 { int a, b, c, d, e; };
union U8 { int a[2]; long long ll; };

__attribute__((noinline)) static void show_s8(int n, ...) {
    va_list ap; va_start(ap, n);
    for (int i = 0; i < n; i++) {
        struct S8 s = va_arg(ap, struct S8);
        printf("s8[%d]=%d,%d ", i, s.a, s.b);
    }
    va_end(ap); printf("\n");
}
__attribute__((noinline)) static void show_s5(int n, ...) {
    va_list ap; va_start(ap, n);
    struct S5 s;
    s = va_arg(ap, struct S5);
    int tail = va_arg(ap, int);
    printf("s5=%d%d%d%d%d tail=%d\n", s.c[0], s.c[1], s.c[2], s.c[3], s.c[4], tail);
    va_end(ap);
}
__attribute__((noinline)) static void show_s12(int n, ...) {
    va_list ap; va_start(ap, n);
    struct S12 s = va_arg(ap, struct S12);
    int tail = va_arg(ap, int);
    printf("s12=%d,%d,%d tail=%d\n", s.a, s.b, s.c, tail);
    va_end(ap);
}
__attribute__((noinline)) static void show_sdi(int n, ...) {
    va_list ap; va_start(ap, n);
    struct SDI s = va_arg(ap, struct SDI);
    int tail = va_arg(ap, int);
    printf("sdi=%.1f,%d tail=%d\n", s.d, s.i, tail);
    va_end(ap);
}
__attribute__((noinline)) static void show_s1(int n, ...) {
    va_list ap; va_start(ap, n);
    struct S1 s = va_arg(ap, struct S1);
    int tail = va_arg(ap, int);
    printf("s1=%d tail=%d\n", s.c, tail);
    va_end(ap);
}
__attribute__((noinline)) static void show_s16(int n, ...) {
    va_list ap; va_start(ap, n);
    struct S16 s = va_arg(ap, struct S16);
    int tail = va_arg(ap, int);
    printf("s16=%d,%d,%d,%d tail=%d\n", s.a, s.b, s.c, s.d, tail);
    va_end(ap);
}
__attribute__((noinline)) static void show_s20(int n, ...) {
    va_list ap; va_start(ap, n);
    struct S20 s = va_arg(ap, struct S20);
    int tail = va_arg(ap, int);
    printf("s20=%d,%d,%d,%d,%d tail=%d\n", s.a, s.b, s.c, s.d, s.e, tail);
    va_end(ap);
}
__attribute__((noinline)) static void show_u8(int n, ...) {
    va_list ap; va_start(ap, n);
    union U8 u = va_arg(ap, union U8);
    int tail = va_arg(ap, int);
    printf("u8=%d,%d tail=%d\n", u.a[0], u.a[1], tail);
    va_end(ap);
}
__attribute__((noinline)) static void show_mix(int n, ...) {
    va_list ap; va_start(ap, n);
    int a = va_arg(ap, int);
    long long b = va_arg(ap, long long);
    struct S8 s = va_arg(ap, struct S8);
    int tail = va_arg(ap, int);
    printf("mix a=%d b=%lld s8=%d,%d tail=%d\n", a, b, s.a, s.b, tail);
    va_end(ap);
}
__attribute__((noinline)) static void show_spill(int n, ...) {
    va_list ap; va_start(ap, n);
    long long sum = 0;
    for (int i = 0; i < 6; i++) sum += va_arg(ap, int);
    struct S8 s = va_arg(ap, struct S8);
    int tail = va_arg(ap, int);
    printf("spill sum=%lld s8=%d,%d tail=%d\n", sum, s.a, s.b, tail);
    va_end(ap);
}
__attribute__((noinline)) static void show_copy(int n, ...) {
    va_list ap; va_start(ap, n);
    va_list ap2; va_copy(ap2, ap);
    struct S8 s = va_arg(ap, struct S8);
    int t1 = va_arg(ap, int);
    struct S8 s2 = va_arg(ap2, struct S8);
    int t2 = va_arg(ap2, int);
    printf("copy=%d,%d,%d / %d,%d,%d\n", s.a, s.b, t1, s2.a, s2.b, t2);
    va_end(ap); va_end(ap2);
}
__attribute__((noinline)) static int s8_sum(struct S8 s) { return s.a + s.b; }
__attribute__((noinline)) static void show_pass(int n, ...) {
    va_list ap; va_start(ap, n);
    int sum = s8_sum(va_arg(ap, struct S8));
    int member = va_arg(ap, struct S8).b;
    printf("pass sum=%d member=%d\n", sum, member);
    va_end(ap);
}

__attribute__((noinline)) static void show_named8(int x, struct S8 s, ...) {
    va_list ap; va_start(ap, s);
    int tail = va_arg(ap, int);
    printf("named8 x=%d s=%d,%d tail=%d\n", x, s.a, s.b, tail);
    va_end(ap);
}
__attribute__((noinline)) static void show_named12(int x, struct S12 s, ...) {
    va_list ap; va_start(ap, s);
    int tail = va_arg(ap, int);
    printf("named12 x=%d s=%d,%d,%d tail=%d\n", x, s.a, s.b, s.c, tail);
    va_end(ap);
}
__attribute__((noinline)) static void show_named5(struct S5 s, ...) {
    va_list ap; va_start(ap, s);
    int tail = va_arg(ap, int);
    printf("named5 s=%d%d%d%d%d tail=%d\n", s.c[0], s.c[1], s.c[2], s.c[3], s.c[4], tail);
    va_end(ap);
}

int main(void) {
    struct S8 a = {11, 22}, b = {33, 44};
    show_s8(2, a, b);
    struct S5 s5 = {{1, 2, 3, 4, 5}};
    show_s5(1, s5, 99);
    struct S12 s12 = {7, 8, 9};
    show_s12(1, s12, 99);
    struct SDI sdi = {2.5, 42};
    show_sdi(1, sdi, 99);
    struct S1 s1 = {65};
    show_s1(1, s1, 99);
    struct S16 s16 = {1, 2, 3, 4};
    show_s16(1, s16, 99);
    struct S20 s20 = {1, 2, 3, 4, 5};
    show_s20(1, s20, 99);
    union U8 u; u.a[0] = 11; u.a[1] = 22;
    show_u8(1, u, 99);
    show_mix(4, 5, 1234567890123LL, a, 99);
    show_spill(8, 1, 2, 3, 4, 5, 6, a, 99);
    show_copy(1, a, 99);
    show_pass(2, a, b);
    show_named8(3, a, 99);
    show_named12(3, s12, 99);
    show_named5(s5, 99);
    printf("done\n");
    return 0;
}
