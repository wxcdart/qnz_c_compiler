#include <stdarg.h>
#include <stdint.h>

typedef uint32_t words4 __attribute__((vector_size(16)));
struct result4 { uint32_t a, b, c, d; };
words4 vec_fixed(uint32_t seed);
words4 vec_var(uint32_t seed, ...);
struct result4 same_size_aggregate(uint32_t seed);

#ifdef PROVIDER
__attribute__((noinline)) words4 vec_fixed(uint32_t seed) {
    return (words4){seed, seed ^ 0x80000000u, seed + 11u, seed ^ 0xfedcba98u};
}
__attribute__((noinline)) words4 vec_var(uint32_t seed, ...) {
    va_list ap;
    va_start(ap, seed);
    uint32_t twist = va_arg(ap, uint32_t);
    va_end(ap);
    return (words4){seed, twist, seed + twist, seed ^ twist};
}
__attribute__((noinline)) struct result4 same_size_aggregate(uint32_t seed) {
    return (struct result4){seed, seed ^ 0x80000000u, seed + 11u, seed ^ 0xfedcba98u};
}
#endif

#ifdef CALLER
static words4 (*volatile fixed_indirect)(uint32_t) = vec_fixed;
static words4 (*volatile var_indirect)(uint32_t, ...) = vec_var;
int main(int argc, char **argv) {
    if (argc != 2) return 90;
    volatile uint32_t source = 0x10203040u;
    uint32_t seed = source, twist = 0xabcdef01u;
    words4 v;
    switch (argv[1][0]) {
    case 'f': v = vec_fixed(seed); break;
    case 'i': v = fixed_indirect(seed); break;
    case 'v': v = vec_var(seed, twist); break;
    case 'j': v = var_indirect(seed, twist); break;
    case 's': {
        struct result4 s = same_size_aggregate(seed);
        return !(s.a == seed && s.b == (seed ^ 0x80000000u) &&
                 s.c == seed + 11u && s.d == (seed ^ 0xfedcba98u));
    }
    default: return 91;
    }
    if (argv[1][0] == 'v' || argv[1][0] == 'j')
        return !(v[0] == seed && v[1] == twist && v[2] == seed + twist && v[3] == (seed ^ twist));
    return !(v[0] == seed && v[1] == (seed ^ 0x80000000u) &&
             v[2] == seed + 11u && v[3] == (seed ^ 0xfedcba98u));
}
#endif
