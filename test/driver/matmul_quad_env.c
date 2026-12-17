/* Independent scalar SSE2 oracle; ZeroCC compiles matmul_quad_kernel.c. */
#define _POSIX_C_SOURCE 200809L
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <xmmintrin.h>

#ifndef MATMUL_COLS
#define MATMUL_COLS 7
#endif
#define ROWS 2
#define DEPTH 5

void quad_set(const uint64_t *av, const uint64_t *bv, uint64_t sentinel);
void quad_get(uint64_t *result);
void quad_mm(void);

static uint64_t as_bits(double x) { uint64_t u; memcpy(&u, &x, 8); return u; }
static double as_double(uint64_t u) { double x; memcpy(&x, &u, 8); return x; }

static void scalar(const uint64_t *a, const uint64_t *b, uint64_t *result) {
    for (int i = 0; i < ROWS; ++i) for (int j = 0; j < MATMUL_COLS; ++j) {
        double s = 0;
        for (int k = 0; k < DEPTH; ++k) {
            double x = as_double(a[i * DEPTH + k]), y = as_double(b[k * MATMUL_COLS + j]);
            __asm__ volatile("mulsd %1,%0" : "+x"(x) : "x"(y));
            __asm__ volatile("addsd %1,%0" : "+x"(s) : "x"(x));
        }
        result[i * MATMUL_COLS + j] = as_bits(s);
    }
}

static int compare_masked(void) {
    const uint64_t mixed[] = {0x7ff800000000000aULL, 0x8000000000000000ULL, 1,
        0x4350000000000000ULL, 0x3ff0000000000000ULL, 0xc350000000000000ULL,
        0x7ff80000000000b1ULL, 0x7ff0000000000042ULL, 0x7fefffffffffffffULL,
        0x7ff0000000000000ULL, 0, 0xfff0000000000000ULL};
    uint64_t a[ROWS * DEPTH], b[DEPTH * MATMUL_COLS];
    uint64_t want[ROWS * MATMUL_COLS], got[ROWS * MATMUL_COLS];
    const unsigned nm = sizeof mixed / sizeof mixed[0];
    for (unsigned pattern = 0; pattern < 3; ++pattern) {
        for (unsigned i = 0; i < sizeof a / sizeof a[0]; ++i)
            a[i] = pattern ? mixed[(i * 5 + pattern) % nm] : as_bits((double)i - 4.0);
        for (unsigned i = 0; i < sizeof b / sizeof b[0]; ++i)
            b[i] = pattern ? mixed[(i * 7 + 2 * pattern) % nm] : as_bits(2.25 - (double)i);
        for (unsigned r = 0; r < 4; ++r) for (unsigned mode = 0; mode < 4; ++mode) {
            unsigned csr = 0x1f80u | (r << 13) | ((mode & 1) << 6) | ((mode & 2) << 14) | 4u;
            quad_set(a, b, 0xc05fc00000000000ULL);
            _mm_setcsr(csr);
            scalar(a, b, want);
            unsigned flags = _mm_getcsr();
            _mm_setcsr(csr);
            quad_mm();
            unsigned actual = _mm_getcsr();
            quad_get(got);
            if (flags != actual || memcmp(want, got, sizeof got)) {
                fprintf(stderr, "width %d pattern %u round %u mode %u MXCSR %x != %x\n",
                        MATMUL_COLS, pattern, r, mode, actual, flags);
                return 1;
            }
        }
    }
    return 0;
}

static sigjmp_buf trap_return;
static volatile sig_atomic_t saw_invalid;
static void capture(int signo) {
    saw_invalid = signo == SIGFPE;
    siglongjmp(trap_return, 1);
}

static int check_trap(int col) {
    const uint64_t one = 0x3ff0000000000000ULL, inf = 0x7ff0000000000000ULL;
    const uint64_t stop = 0xc05fc00000000000ULL;
    uint64_t a[ROWS * DEPTH], b[DEPTH * MATMUL_COLS], got[ROWS * MATMUL_COLS];
    for (int i = 0; i < ROWS * DEPTH; ++i) a[i] = i % DEPTH ? one : 0;
    for (int i = 0; i < DEPTH * MATMUL_COLS; ++i) b[i] = one;
    b[col] = inf;
    quad_set(a, b, stop);
    saw_invalid = 0;
    if (sigsetjmp(trap_return, 1) == 0) {
        _mm_setcsr(0x1f00u);
        quad_mm();
    }
    _mm_setcsr(0x1f80u);
    quad_get(got);
    if (!saw_invalid) return 1;
    for (int j = 0; j < ROWS * MATMUL_COLS; ++j)
        if (got[j] != (j < col ? as_bits(4.0) : stop)) return 2;
    return 0;
}

int main(void) {
    const unsigned saved = _mm_getcsr();
    int rc = compare_masked();
    struct sigaction action = {0};
    action.sa_handler = capture;
    sigemptyset(&action.sa_mask);
    if (!rc && sigaction(SIGFPE, &action, NULL)) rc = 3;
    for (int i = 0; !rc && i < MATMUL_COLS; ++i) rc = check_trap(i);
    _mm_setcsr(saved);
    if (rc) return rc;
    puts("four-column matmul environment ok");
    return 0;
}
