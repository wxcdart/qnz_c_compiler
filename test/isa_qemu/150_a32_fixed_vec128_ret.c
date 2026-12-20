/* Sprint 887: fixed AAPCS-VFP 128-bit vector returns use D0 and D1.
 * isa-skip: x86_64 aarch64 riscv64 riscv32
 * Define A32_VECTOR_CALLER or A32_VECTOR_PROVIDER for GCC interop.
 */
#include <stdint.h>

typedef float f4 __attribute__((vector_size(16)));
typedef uint32_t u4 __attribute__((vector_size(16)));
typedef union { f4 v; uint32_t u[4]; } float_bits;

f4 make_vector(void);
f4 add_vectors(f4 a, f4 b);
f4 preserve_bits(f4 a);
u4 make_words(unsigned int x);

#ifndef A32_VECTOR_CALLER
__attribute__((noinline)) f4 make_vector(void) { return (f4){2.5f, -4, 9, 15}; }
__attribute__((noinline)) f4 add_vectors(f4 a, f4 b) { return a + b; }
__attribute__((noinline)) f4 preserve_bits(f4 a) { return a; }
__attribute__((noinline)) u4 make_words(unsigned int x) {
    u4 v = {x ^ 0x80000000U, x + 1, x - 7, x | 0xa0000000U};
    return v;
}
#endif

#ifndef A32_VECTOR_PROVIDER
static f4 (*volatile get_indirect)(void) = make_vector;
static f4 (*volatile identity_indirect)(f4) = preserve_bits;
int main(void) {
    f4 a = make_vector();
    if (a[0] != 2.5f || a[1] != -4 || a[2] != 9 || a[3] != 15) return 1;
    f4 b = get_indirect();
    if (b[0] != 2.5f || b[1] != -4 || b[2] != 9 || b[3] != 15) return 5;
    f4 c = add_vectors(a, b);
    if (c[0] != 5 || c[1] != -8 || c[2] != 18 || c[3] != 30) return 2;
    float_bits in = {.u = {0xffc12345U, 0x80000000U, 0x7fc6789aU, 0x00000001U}}, out;
    out.v = identity_indirect(in.v);
    for (unsigned int i = 0; i < 4; ++i)
        if (out.u[i] != in.u[i]) return 3;
    u4 words = make_words(0x1357U);
    if (words[0] != 0x80001357U || words[1] != 0x1358U ||
        words[2] != 0x1350U || words[3] != 0xa0001357U) return 4;
    return 0;
}
#endif
