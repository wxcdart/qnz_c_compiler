/* GCC oracle for ZeroCC's x86-64 packed matmul FP environment. */
#define _POSIX_C_SOURCE 200809L
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <xmmintrin.h>

void matmul_env_set(const uint64_t *a, const uint64_t *b, uint64_t sentinel);
void matmul_env_get(uint64_t *out);
void matmul_env_step(void);

static uint64_t as_bits(double d) {
    uint64_t u;
    memcpy(&u, &d, sizeof u);
    return u;
}

static double as_double(uint64_t u) {
    double d;
    memcpy(&d, &u, sizeof d);
    return d;
}

/* Keep source/destination operand roles, even when both inputs are NaNs. */
static void scalar_reference(const uint64_t *a, const uint64_t *b, uint64_t *out) {
    for (int i = 0; i < 2; ++i) for (int j = 0; j < 3; ++j) {
        double s = 0;
        for (int k = 0; k < 3; ++k) {
            double x = as_double(a[i * 3 + k]), y = as_double(b[k * 3 + j]);
            __asm__ volatile("mulsd %1,%0" : "+x"(x) : "x"(y));
            __asm__ volatile("addsd %1,%0" : "+x"(s) : "x"(x));
        }
        out[i * 3 + j] = as_bits(s);
    }
}

static int compare_bits_and_flags(unsigned baseline) {
    const uint64_t a[] = { 0x7ff800000000000aULL, 0x8000000000000000ULL, 1,
                           0x4350000000000000ULL, 0x3ff0000000000000ULL, 0xc350000000000000ULL };
    const uint64_t b[] = { 0x7ff800000000000bULL, 0x7ff0000000000000ULL, 0x3ff0000000000000ULL,
                           0x3ff0000000000000ULL, 0x7ff0000000000042ULL, 0x3ff0000000000000ULL,
                           0x3ff0000000000000ULL, 0x4008000000000000ULL, 0x3ff0000000000000ULL };
    for (unsigned rounding = 0; rounding < 4; ++rounding) {
        const unsigned control = baseline | (rounding << 13) | 4; /* Retain a prior sticky bit. */
        uint64_t want[6], got[6];
        matmul_env_set(a, b, 0);
        _mm_setcsr(control);
        scalar_reference(a, b, want);
        unsigned flags = _mm_getcsr();
        _mm_setcsr(control);
        matmul_env_step();
        unsigned actual = _mm_getcsr();
        matmul_env_get(got);
        if (flags != actual || memcmp(want, got, sizeof got)) {
            for (int i = 0; i < 6; ++i) if (want[i] != got[i])
                fprintf(stderr, "rounding %u cell %d bits %llx != %llx\n", rounding, i,
                        (unsigned long long)want[i], (unsigned long long)got[i]);
            fprintf(stderr, "rounding %u MXCSR %x != %x\n", rounding, flags, actual);
            return 1;
        }
    }
    return 0;
}

static sigjmp_buf trap_return;
static volatile sig_atomic_t saw_invalid;

static void trap(int signo) {
    saw_invalid = signo == SIGFPE;
    siglongjmp(trap_return, 1);
}

static int compare_trap_order(unsigned baseline) {
    const uint64_t a[] = { 0, 0x3ff0000000000000ULL, 0x4000000000000000ULL,
                           0, 0x3ff0000000000000ULL, 0x4000000000000000ULL };
    const uint64_t one = 0x3ff0000000000000ULL, inf = 0x7ff0000000000000ULL;
    const uint64_t b[] = { one, inf, one, one, one, one, one, one, one };
    const uint64_t sentinel = 0xc05fc00000000000ULL;
    struct sigaction handler = {0};
    handler.sa_handler = trap;
    sigemptyset(&handler.sa_mask);
    if (sigaction(SIGFPE, &handler, NULL)) return 1;
    matmul_env_set(a, b, sentinel);
    if (sigsetjmp(trap_return, 1) == 0) {
        _mm_setcsr(baseline & ~0x80u); /* Unmask only the invalid-operation exception. */
        matmul_env_step();
    }
    _mm_setcsr(baseline);
    uint64_t result[6];
    matmul_env_get(result);
    if (!saw_invalid || result[0] != as_bits(3.0)) return 2;
    for (int i = 1; i < 6; ++i) if (result[i] != sentinel) return 3;
    return 0;
}

int main(void) {
    unsigned saved = _mm_getcsr();
    unsigned baseline = (saved & ~0xe07fu) | 0x1f80u; /* Masked, nearest, no DAZ/FTZ, no prior flags. */
    int a = compare_bits_and_flags(baseline);
    int b = a ? 0 : compare_trap_order(baseline);
    _mm_setcsr(saved);
    if (a || b) {
        fprintf(stderr, "packed matmul environment failed: bits=%d trap=%d\n", a, b);
        return 1;
    }
    puts("packed matmul environment ok");
    return 0;
}
