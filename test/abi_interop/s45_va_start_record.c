/* Sprint 1315: variadic reads after a named record on the stack.
 * expect: 73810
 * expect: 75810
 * expect: 76810
 * expect: 73810
 * expect: 75810
 * expect: 76810
 */
#include "s45_va_start_record.h"
int printf(const char *, ...);

#define RUN(P) do {                                             \
    Big b = { { 1, 2, 3 } };                                    \
    Wide w = { { 4, 5 } };                                      \
    Ld l = { 6 };                                               \
    printf("%ld\n", P##_big(1, 2, 3, 4, 5, 6, 7, b, 8L, 9L));   \
    printf("%ld\n", P##_wide(1, 2, 3, 4, 5, 6, 7, w, 8L, 9L));  \
    printf("%ld\n", P##_ld(1, 2, 3, 4, 5, 6, 7, l, 8L, 9L));    \
} while (0)

int main(void) {
    RUN(zc);
    RUN(gc);
    return 0;
}
