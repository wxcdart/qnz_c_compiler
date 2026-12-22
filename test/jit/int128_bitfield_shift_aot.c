/* Sprint 979: __int128 bitfield compound shift lowers to the zero_rt
 * helpers zc_shl128_v/zc_shr128_v; AOT linking must resolve them from
 * the zero_rt archive (cold-tree omission gave undefined references). */
#include <stdio.h>

struct S { __int128 a:70; unsigned __int128 b:70; };

int main(int argc, char **argv) {
    (void)argv;
    struct S s;
    s.a = argc;
    s.a <<= 2;
    s.b = (unsigned __int128)(argc + 1) << 65;
    s.b >>= 3;
    printf("%lld %llx\n", (long long)s.a,
           (unsigned long long)(s.b >> 64));
    return 0;
}
