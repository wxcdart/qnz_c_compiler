/* Sprint 471: _Bool is a real type, not a char. Conversions normalize to
 * 0/1 (C99 6.3.1.2): int/float/double -> _Bool, parameters, returns,
 * struct members, bit-fields, and stores through a _Bool pointer (a byte
 * store must not leave stale bytes for a later wide read). */
#include <stdio.h>
__attribute__((noinline)) int flips(void) {
    _Bool b = 0;
    for (int i = 0; i < 40; i++) b = !b;
    return b;
}
__attribute__((noinline)) int from_float(double d, float f) {
    _Bool a = d; _Bool b = f;
    return a * 2 + b;
}
__attribute__((noinline)) _Bool takes_bool(_Bool p) { return !p; }
struct S { _Bool m; _Bool bf : 1; int x; };
__attribute__((noinline)) int member(int v) {
    struct S s; s.m = v; s.bf = v; s.x = 0;
    return s.m * 2 + s.bf + s.x;
}
__attribute__((noinline)) int ptr_store(unsigned u) {
    _Bool b; _Bool *p = &b; *p = u;
    return b;
}
int main(void) {
    printf("%d %d%d%d %d %d %d %d %d%d%d\n",
           flips(),
           from_float(0.0, 0.0f), from_float(0.5, -0.0f), from_float(-2.5, 1.0f),
           takes_bool(0), takes_bool(7),
           member(0), member(3),
           ptr_store(0), ptr_store(1u << 8), ptr_store(255));
    return 0;
}
