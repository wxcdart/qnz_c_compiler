/* Sprint 885: fixed AAPCS64 two-float record arguments and returns.
 * isa-skip: x86_64 aarch32 riscv64 riscv32
 * Define HFA_PAIR_CALLER or HFA_PAIR_PROVIDER for split-TU GCC interop.
 */
#include <stdint.h>

typedef struct { float x, y; } pair;
typedef struct { float lanes[2]; } array_pair;
typedef struct { float x; uint32_t y; } mixed;

pair rotate(pair x);
pair identity(pair x);
array_pair step_array(array_pair x);
mixed step_mixed(mixed x);
float exhausted(float f0, float f1, float f2, float f3, float f4,
                float f5, float f6, pair x, float next, int integer);

#ifndef HFA_PAIR_CALLER
__attribute__((noinline)) pair rotate(pair x) {
    pair p = {x.y - 1, x.x + 2};
    return p;
}
__attribute__((noinline)) pair identity(pair x) { return x; }
__attribute__((noinline)) array_pair step_array(array_pair x) {
    return (array_pair){{x.lanes[0] + 1, x.lanes[1] - 2}};
}
__attribute__((noinline)) mixed step_mixed(mixed x) {
    return (mixed){x.x + 1, x.y ^ 0xaabbccddU};
}
__attribute__((noinline)) float exhausted(float f0, float f1, float f2, float f3, float f4,
                                           float f5, float f6, pair x, float next, int integer) {
    return f0 + f1 + f2 + f3 + f4 + f5 + f6 + x.x - x.y + next + integer;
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
    mixed m = step_mixed((mixed){-1, 0x11223344U});
    if (m.x != 0 || m.y != 0xbb99ff99U) return 5;
    union { pair floats; uint32_t bits[2]; } in = {.bits = {0xffc12345U, 0x80000000U}}, out;
    out.floats = identity(in.floats);
    if (out.bits[0] != in.bits[0] || out.bits[1] != in.bits[1]) return 6;
    return 0;
}
#endif
