/* Sprint 886: fixed RV64 LP64D two-float record arguments and returns.
 * isa-skip: x86_64 aarch32 aarch64 riscv32
 * Define HFA_PAIR_CALLER or HFA_PAIR_PROVIDER for split-TU GCC interop.
 */
#include <stdint.h>

typedef struct { float x, y; } pair;
typedef struct { float lanes[2]; } array_pair;
typedef struct { uint32_t x, y; } integer_pair;

pair rotate(pair x);
pair identity(pair x);
array_pair step_array(array_pair x);
integer_pair step_integer(integer_pair x);
float exhausted(float f0, float f1, float f2, float f3, float f4,
                float f5, float f6, pair x, float next, int integer);
float exhausted_stack(int i0, int i1, int i2, int i3, int i4, int i5, int i6, int i7,
                      float f0, float f1, float f2, float f3, float f4, float f5,
                      float f6, pair x, float next);

#ifndef HFA_PAIR_CALLER
__attribute__((noinline)) pair rotate(pair x) {
    pair p = {x.y - 1, x.x + 2};
    return p;
}
__attribute__((noinline)) pair identity(pair x) { return x; }
__attribute__((noinline)) array_pair step_array(array_pair x) {
    return (array_pair){{x.lanes[0] + 1, x.lanes[1] - 2}};
}
__attribute__((noinline)) integer_pair step_integer(integer_pair x) {
    return (integer_pair){x.x + 1, x.y ^ 0xaabbccddU};
}
__attribute__((noinline)) float exhausted(float f0, float f1, float f2, float f3, float f4,
                                           float f5, float f6, pair x, float next, int integer) {
    return f0 + f1 + f2 + f3 + f4 + f5 + f6 + x.x - x.y + next + integer;
}
__attribute__((noinline)) float exhausted_stack(int i0, int i1, int i2, int i3,
                                                int i4, int i5, int i6, int i7,
                                                float f0, float f1, float f2, float f3,
                                                float f4, float f5, float f6, pair x, float next) {
    return i0 + i1 + i2 + i3 + i4 + i5 + i6 + i7 +
        f0 + f1 + f2 + f3 + f4 + f5 + f6 + x.x - x.y + next;
}
#endif

#ifndef HFA_PAIR_PROVIDER
static pair (*volatile pointer_call)(pair) = rotate;
int main(void) {
    pair got = rotate((pair){3.25f, -7.75f});
    if (got.x != -8.75f || got.y != 5.25f) return 1;
    got = pointer_call(got);
    if (got.x != 4.25f || got.y != -6.75f) return 2;
    array_pair a = step_array((array_pair){{-1, 3}});
    if (a.lanes[0] != 0 || a.lanes[1] != 1) return 3;
    if (exhausted(1, 2, 3, 4, 5, 6, 7, (pair){10, 2}, 4, 5) != 45) return 4;
    integer_pair m = step_integer((integer_pair){8, 0x11223344U});
    if (m.x != 9 || m.y != 0xbb99ff99U) return 5;
    union { pair floats; uint32_t bits[2]; } in = {.bits = {0xffc12345U, 0x80000000U}}, out;
    out.floats = identity(in.floats);
    if (out.bits[0] != in.bits[0] || out.bits[1] != in.bits[1]) return 6;
    if (exhausted_stack(1, 2, 3, 4, 5, 6, 7, 8, 1, 2, 3, 4, 5, 6, 7,
                        (pair){10, 2}, 4) != 76) return 7;
    return 0;
}
#endif
