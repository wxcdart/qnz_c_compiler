/* The <stdint.h> 64-bit and pointer types have the same rank as long on LP64
 * and long long (64-bit) or int (pointers) on ILP32, as with musl. */
#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* A 64-bit type is long exactly when long is 64 bits wide. */
#define IS_64(t) _Generic((t)0, long: sizeof(long) == 8, long long: sizeof(long) == 4, default: 0)
#define IS_U64(t) _Generic((t)0, unsigned long: sizeof(long) == 8, \
                           unsigned long long: sizeof(long) == 4, default: 0)

_Static_assert(IS_64(int64_t), "int64_t");
_Static_assert(IS_U64(uint64_t), "uint64_t");
_Static_assert(IS_64(intmax_t), "intmax_t");
_Static_assert(IS_U64(uintmax_t), "uintmax_t");
_Static_assert(IS_64(int_least64_t), "int_least64_t");
_Static_assert(IS_64(int_fast64_t), "int_fast64_t");

int main(void) {
    int64_t a = INT64_C(-5000000000);
    uint64_t b = UINT64_C(5000000000);
    intptr_t p = INTPTR_MAX;
    int_fast16_t f = INT_FAST16_MAX;
    uint_fast8_t g = UINT_FAST8_MAX;
    int_least16_t h = INT_LEAST16_MIN;
    printf("%" PRId64 " %" PRIu64 " %" PRIx64 "\n", a, b, b);
    printf("%d %d %d\n", INT64_MAX == INTMAX_MAX, UINT64_MAX == UINTMAX_MAX, p > 0);
    /* Fast-type widths differ between C libraries; print only what C fixes. */
    printf("%d %d %d\n", f >= INT16_MAX, (int)g, (int)h);
    printf("%d %d\n", (int)sizeof(int_least8_t), INT64_MIN < 0);
    int64_t x = 0;
    int64_t *q = &x;
    long long wide = INT64_MIN;
    *q = wide;
    printf("%" PRId64 "\n", x);
    return 0;
}
