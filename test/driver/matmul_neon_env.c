/* Independent AArch64 FP oracle, built with GCC against ZeroCC's kernel TU. */
#define _POSIX_C_SOURCE 200809L
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void matmul_env_set(const uint64_t*, const uint64_t*, uint64_t);
void matmul_env_get(uint64_t*);
void matmul_env_step(void);

static inline uint64_t fpcr(void) { uint64_t x; __asm__ volatile("mrs %0, fpcr":"=r"(x)::"memory"); return x; }
static inline uint64_t fpsr(void) { uint64_t x; __asm__ volatile("mrs %0, fpsr":"=r"(x)::"memory"); return x; }
static inline void setcr(uint64_t x) { __asm__ volatile("msr fpcr, %0; isb"::"r"(x):"memory"); }
static inline void setsr(uint64_t x) { __asm__ volatile("msr fpsr, %0"::"r"(x):"memory"); }
static double from(uint64_t x) { double f; memcpy(&f,&x,8); return f; }
static uint64_t bits(double f) { uint64_t x; memcpy(&x,&f,8); return x; }

static void ref(const uint64_t *a, const uint64_t *b, uint64_t *out) {
    for (int i=0;i<2;++i) for (int j=0;j<3;++j) {
        double sum=0;
        for (int k=0;k<3;++k) {
            double x=from(a[i*3+k]), y=from(b[k*3+j]);
            __asm__ volatile("fmul %d0, %d1, %d2" : "=w"(x) : "w"(x), "w"(y));
            __asm__ volatile("fadd %d0, %d1, %d2" : "=w"(sum) : "w"(sum), "w"(x));
        }
        out[i*3+j]=bits(sum);
    }
}

static sigjmp_buf trap_return;
static volatile sig_atomic_t saw_trap;

static void trap(int signo) {
    saw_trap = signo == SIGFPE;
    siglongjmp(trap_return, 1);
}

/* Invalid 0*Inf in the second column at k=0. Column 0 must already
 * be stored, with no output after it touched. N2 and QEMU expose IOE as
 * read-as-zero; report lack of support rather than pretending to trap. */
static int trap_order(uint64_t saved) {
    const uint64_t one = UINT64_C(0x3ff0000000000000);
    const uint64_t inf = UINT64_C(0x7ff0000000000000);
    const uint64_t a[6] = {0, one, one, 0, one, one};
    const uint64_t b[9] = {one, inf, one, one, one, one, one, one, one};
    const uint64_t sentinel = UINT64_C(0xc05fc00000000000);
    const uint64_t base = saved & ~UINT64_C(0x03c09f07);
    const uint64_t ioe = UINT64_C(1) << 8;
    setcr(base | ioe);
    uint64_t readback = fpcr();
    setcr(base);
    if (!(readback & ioe)) {
        puts("AArch64 FP trap order unavailable: FPCR.IOE is read-as-zero");
        return 0;
    }
    struct sigaction action = {0};
    action.sa_handler = trap;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGFPE, &action, NULL)) return 1;
    matmul_env_set(a, b, sentinel);
    if (sigsetjmp(trap_return, 1) == 0) {
        setsr(0);
        setcr(base | ioe);
        matmul_env_step();
    }
    setcr(base);
    uint64_t out[6];
    matmul_env_get(out);
    if (!saw_trap || out[0] != bits(2.0)) return 1;
    for (int i = 1; i < 6; ++i) if (out[i] != sentinel) return 1;
    puts("AArch64 FP trap order passed: first column stored before SIGFPE");
    return 0;
}

int main(void) {
    static const uint64_t a[][6]={
        {0x7ff800000000000aULL, 0x8000000000000000ULL, 1, 0x4350000000000000ULL, 0x3ff0000000000000ULL, 0xc350000000000000ULL},
        {0x3ff0000002000000ULL, 0xbff0000000000000ULL, 0, 0x7fefffffffffffffULL, 0x0010000000000000ULL, 0x8000000000000000ULL},
        {1, 0x8000000000000001ULL, 0x8000000000000000ULL, 0, 0x8000000000000000ULL, 0x8000000000000000ULL},
    };
    static const uint64_t b[][9]={
        {0x7ff800000000000bULL,0x7ff0000000000000ULL,0x3ff0000000000000ULL,0x3ff0000000000000ULL,0x7ff0000000000042ULL,0x3ff0000000000000ULL,0x3ff0000000000000ULL,0x4008000000000000ULL,0x3ff0000000000000ULL},
        {0x3feffffffc000000ULL,0x4000000000000000ULL,0x3fe0000000000000ULL,0x3ff0000000000000ULL,0x3fe0000000000000ULL,0x3ff0000000000000ULL,0,0,0},
        {0x3ff0000000000000ULL,0x8000000000000000ULL,0x3fe0000000000000ULL,0x3ff0000000000000ULL,0x3ff0000000000000ULL,0x8000000000000000ULL,0x3ff0000000000000ULL,0x3ff0000000000000ULL,0x3ff0000000000000ULL},
    };
    uint64_t old_cr=fpcr(), old_sr=fpsr();
    int bad=0;
    for (unsigned env=0;env<16;++env) for (unsigned k=0;k<3;++k) {
        uint64_t control=(old_cr & ~UINT64_C(0x03c09f07)) | ((uint64_t)env<<22);
        uint64_t expected[6], got[6];
        matmul_env_set(a[k],b[k],UINT64_C(0xdeadbeefdeadbeef));
        setcr(control); setsr(2);
        if (fpcr()!=control) { printf("FPCR mode unavailable: %u\n",env); bad=1; goto done; }
        ref(a[k],b[k],expected); uint64_t flags=fpsr();
        setcr(control); setsr(2);
        matmul_env_step(); uint64_t sf=fpsr(), cf=fpcr();
        matmul_env_get(got);
        if (sf!=flags || cf!=control || memcmp(expected,got,sizeof(got))) {
            printf("mismatch env=%u shape=%u flags=%llx/%llx\n",env,k,(unsigned long long)sf,(unsigned long long)flags);
            bad=1; goto done;
        }
    }
    puts("48 AArch64 FPCR/FPSR cases matched the scalar oracle");
    bad = trap_order(old_cr);
    if (bad) fputs("AArch64 trap order check failed\n", stderr);
done:
    setcr(old_cr);
    setsr(old_sr);
    return bad;
}
