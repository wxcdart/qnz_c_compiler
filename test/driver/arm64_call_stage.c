#include <stddef.h>
#include <string.h>

extern long sink3(long, long, long);
extern long sink9(long, long, long, long, long, long, long, long, long);
extern double sink_mix(long, long, long, long, long, long, long, long, long,
                       double, double, double, double, double, double, double, double, double);
extern long sink_var(unsigned, ...);

typedef long (*F3)(long, long, long);

__attribute__((noinline)) void copy_words(unsigned long *to, const unsigned long *from, size_t count) {
    memcpy(to, from, count * sizeof(*to));
}

__attribute__((noinline)) long reg_args(long a, long b, long c) { return sink3(c, a, b); }
__attribute__((noinline)) long indirect(F3 f, long a, long b, long c) { return f(b, c, a); }
__attribute__((noinline)) long stack_args(long a) { return sink9(a, a+1, a+2, a+3, a+4, a+5, a+6, a+7, a+8); }
__attribute__((noinline)) double mixed_args(long a, double b) {
    return sink_mix(a, a+1, a+2, a+3, a+4, a+5, a+6, a+7, a+8,
                    b, b+1, b+2, b+3, b+4, b+5, b+6, b+7, b+8);
}
__attribute__((noinline)) long var_args(long a) {
    return sink_var(9, a, a+1, a+2, a+3, a+4, a+5, a+6, a+7, a+8);
}
