/* Sprint 868: exact ext80 payloads across GCC and ZeroCC boundaries. */
// expect: gc=1111111 zc=1111111
#include <stdio.h>
#include <stdint.h>
#include <string.h>

struct pair { long double a, b; };
union x87_only { long double a, alias[1]; };
union mixed { long double a; unsigned long bits; };
#define PROVIDER(prefix) \
    long double prefix##_scalar(long double); \
    struct pair prefix##_pair(struct pair); \
    _Complex long double prefix##_complex(_Complex long double); \
    int prefix##_var(int, ...); \
    union x87_only prefix##_x87_only(union x87_only); \
    union mixed prefix##_mixed(union mixed); \
    __attribute__((ms_abi)) long double prefix##_ms(long double)
PROVIDER(gc);
PROVIDER(zc);

static volatile long double sample = 1.0L + 0x1p-24L + 0x1p-54L;
static int exact(long double x, uint64_t sig, uint16_t se) {
    unsigned char raw[sizeof(x)];
    uint64_t got_sig;
    uint16_t got_se;
    memcpy(raw, &x, sizeof(x));
    memcpy(&got_sig, raw, sizeof(got_sig));
    memcpy(&got_se, raw + sizeof(got_sig), sizeof(got_se));
    return got_sig == sig && got_se == se;
}

#define RUN(prefix) do { \
    volatile long double r = prefix##_scalar(sample); \
    struct pair p = prefix##_pair((struct pair){sample, 0x1p-16445L}); \
    _Complex long double in, out; \
    __real__ in = sample; __imag__ in = -0x1p3000L; \
    out = prefix##_complex(in); \
    union x87_only x; x.a = sample; \
    union mixed m; m.a = 0x1p-16445L; \
    x = prefix##_x87_only(x); m = prefix##_mixed(m); \
    printf(#prefix "=%d%d%d%d%d%d%d", \
        exact(r, 0x8000008000000200ULL, 0x3fff), \
        exact(p.a, 1, 0) && exact(p.b, 0x8000008000000200ULL, 0x3fff), \
        exact(__real__ out, 0x8000008000000200ULL, 0x3fff) && \
            exact(__imag__ out, 0x8000000000000000ULL, 0xcbb7), \
        prefix##_var(17, sample, 0x1p-16445L, m, 3.25), \
        exact(x.a, 0x8000008000000200ULL, 0x3fff), exact(m.a, 1, 0), \
        exact(prefix##_ms(sample), 0x8000008000000200ULL, 0x3fff)); \
} while (0)

int main(void) {
    RUN(gc);
    putchar(' ');
    RUN(zc);
    putchar('\n');
    return 0;
}
