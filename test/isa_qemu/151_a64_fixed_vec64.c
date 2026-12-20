/* Sprint 888: fixed AAPCS64 eight-byte GNU vector arguments and results.
 * isa-skip: x86_64 aarch32 riscv64 riscv32
 * Define A64_VEC64_CALLER or A64_VEC64_PROVIDER for GCC interop.
 */
#include <stdint.h>

typedef float f2 __attribute__((vector_size(8)));
typedef uint32_t u2 __attribute__((vector_size(8)));
typedef uint32_t u4 __attribute__((vector_size(16)));
typedef union { f2 v; uint32_t u[2]; } float_bits;

f2 make_vector(void);
f2 add_vectors(f2 a, f2 b);
f2 preserve_bits(f2 a);
u2 make_words(uint32_t x);
uint32_t on_stack(double d0, double d1, double d2, double d3,
                  double d4, double d5, double d6, double d7,
                  u2 a, u4 b, double trailing, uint32_t integer);

#ifndef A64_VEC64_CALLER
__attribute__((noinline)) f2 make_vector(void) { return (f2){-7.5f, 4.75f}; }
__attribute__((noinline)) f2 add_vectors(f2 a, f2 b) { return a + b; }
__attribute__((noinline)) f2 preserve_bits(f2 a) { return a; }
__attribute__((noinline)) u2 make_words(uint32_t x) { return (u2){x ^ 0x80000000U, x + 1}; }
__attribute__((noinline)) uint32_t on_stack(double d0, double d1, double d2, double d3,
                                           double d4, double d5, double d6, double d7,
                                           u2 a, u4 b, double trailing, uint32_t integer) {
    return (uint32_t)(d0 + d1 + d2 + d3 + d4 + d5 + d6 + d7 + trailing) +
        a[0] + 2 * a[1] + b[0] + b[1] + b[2] + 3 * b[3] + integer;
}
#endif

#ifndef A64_VEC64_PROVIDER
static f2 (*volatile get_indirect)(void) = make_vector;
static f2 (*volatile identity_indirect)(f2) = preserve_bits;
int main(void) {
#if defined(__aarch64__) && defined(__GNUC__) && !defined(__ZEROCC__) && !defined(__zerocc__)
    /* AAPCS64 preserves the low 64 bits of v15. Keep a live sentinel
     * here deliberately, independent of GCC's normal register choices. */
    register u2 saved __asm__("d15") = {0x102a4501U, 0xfe963533U};
    __asm__ volatile ("" : "+w"(saved));
#endif
    f2 a = make_vector(), b = get_indirect();
#if defined(__aarch64__) && defined(__GNUC__) && !defined(__ZEROCC__) && !defined(__zerocc__)
    __asm__ volatile ("" : "+w"(saved));
    if (saved[0] != 0x102a4501U || saved[1] != 0xfe963533U) return 6;
#endif
    if (a[0] != -7.5f || a[1] != 4.75f || b[0] != -7.5f || b[1] != 4.75f) return 1;
    f2 c = add_vectors(a, b);
    if (c[0] != -15 || c[1] != 9.5f) return 2;
    float_bits in = {.u = {0xffc12345U, 0x80000000U}}, out;
    out.v = identity_indirect(in.v);
    if (out.u[0] != in.u[0] || out.u[1] != in.u[1]) return 3;
    u2 words = make_words(0x1357U);
    if (words[0] != 0x80001357U || words[1] != 0x1358U) return 4;
    if (on_stack(1, 2, 3, 4, 5, 6, 7, 8, (u2){20, 40},
                 (u4){5, 15, 25, 35}, 9, 13) != 308) return 5;
    return 0;
}
#endif
