#define _POSIX_C_SOURCE 200809L
#include <signal.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define ROWS 2
#define DEPTH 5
static const uint64_t vals[]={0,0x8000000000000000ULL,1,0x8000000000000001ULL,0x7ff800000000000aULL,0xfff80000000000b0ULL,0x7ff000000000001cULL,0x7ff0000000000000ULL,0xfff0000000000000ULL,0x3ff0000000000000ULL,0xbff0000000000000ULL,0x0010000000000000ULL,0x7fefffffffffffffULL,0x4350000000000000ULL,0x3fe0000000000000ULL};
void quad_set(const uint64_t*, const uint64_t*,uint64_t);
void quad_get(uint64_t*);
void quad_mm(void);
static uint64_t rdcr(void) { uint64_t x; __asm__ volatile("mrs %0, fpcr":"=r"(x)::"memory"); return x; }
static uint64_t rdsr(void) { uint64_t x; __asm__ volatile("mrs %0, fpsr":"=r"(x)::"memory"); return x; }
static void wrcr(uint64_t x) { __asm__ volatile("msr fpcr, %0; isb"::"r"(x):"memory"); }
static void wrsr(uint64_t x) { __asm__ volatile("msr fpsr, %0"::"r"(x):"memory"); }
static double f(uint64_t x) { double v; memcpy(&v,&x,8); return v; }
static uint64_t bits(double x) { uint64_t v; memcpy(&v,&x,8); return v; }
static void ref(const uint64_t *a,const uint64_t *b,uint64_t *out) {
    for (int i=0;i<ROWS;i++) for (int j=0;j<MATMUL_COLS;j++) {
        double s=0;
        for(int k=0;k<DEPTH;k++) { double x=f(a[i*DEPTH+k]), y=f(b[k*MATMUL_COLS+j]);
            __asm__ volatile("fmul %d0,%d1,%d2":"=w"(x):"w"(x),"w"(y));
            __asm__ volatile("fadd %d0,%d1,%d2":"=w"(s):"w"(s),"w"(x));
        }
        out[i*MATMUL_COLS+j]=bits(s);
    }
}
static sigjmp_buf trap;
static volatile sig_atomic_t got_trap;
static void handle(int sig) { got_trap=sig==SIGFPE; siglongjmp(trap,1); }
static int exceptions(uint64_t cr) {
    const uint64_t ioe=1ULL<<8, one=bits(1.0), inf=bits(__builtin_inf()), sent=0xdeadbeefdeadbeefULL;
    wrcr(cr|ioe); uint64_t actual=rdcr(); wrcr(cr);
    if (!(actual&ioe)) { puts("FPCR.IOE RAZ; no trap-order claim"); return 0; }
    struct sigaction sa={0}; sa.sa_handler=handle; sigemptyset(&sa.sa_mask); if(sigaction(SIGFPE,&sa,0)) return 1;
    for (int cut=0;cut<MATMUL_COLS;cut++) {
        uint64_t a[ROWS*DEPTH], b[DEPTH*MATMUL_COLS], out[ROWS*MATMUL_COLS];
        for (int i=0;i<ROWS*DEPTH;i++) a[i]=i==0?0:one;
        for (int j=0;j<DEPTH*MATMUL_COLS;j++) b[j]=j==cut?inf:one;
        quad_set(a,b,sent); got_trap=0;
        if(!sigsetjmp(trap,1)) { wrsr(0); wrcr(cr|ioe); quad_mm(); }
        wrcr(cr); quad_get(out);
        if(!got_trap) return 1;
        for(int i=0;i<ROWS*MATMUL_COLS;i++) if(out[i]!=(i<cut?bits(4.0):sent)) return 1;
    }
    printf("%d SIGFPE cutoffs passed\n",MATMUL_COLS); return 0;
}
int main(void) {
    uint64_t origcr=rdcr(), origsr=rdsr(), base=origcr&~0x03c09f07ULL;
    for(unsigned env=0;env<16;env++) for(unsigned sample=0;sample<3;sample++) {
        uint64_t a[ROWS*DEPTH], b[DEPTH*MATMUL_COLS], want[ROWS*MATMUL_COLS], got[ROWS*MATMUL_COLS];
        for(unsigned i=0;i<ROWS*DEPTH;i++) a[i]=vals[(i*3+i/3+sample*7)%15];
        for(unsigned j=0;j<DEPTH*MATMUL_COLS;j++) b[j]=vals[(j*11+j/5+sample*4)%15];
        uint64_t cr=base|((uint64_t)env<<22);
        quad_set(a,b,0xdeadbeefdeadbeefULL);
        wrcr(cr); wrsr(2); ref(a,b,want); uint64_t flags=rdsr();
        wrcr(cr); wrsr(2); quad_mm(); uint64_t gotflags=rdsr(), gotcr=rdcr(); quad_get(got);
        if(gotcr!=cr || flags!=gotflags || memcmp(got,want,sizeof got)) {
            wrcr(origcr); wrsr(origsr);
            for(unsigned i=0;i<ROWS*MATMUL_COLS;i++) if(got[i]!=want[i]) fprintf(stderr,"i=%u got=%llx exp=%llx\n",i,(unsigned long long)got[i],(unsigned long long)want[i]);
            fprintf(stderr,"width %d env %u sample %u flags %llx/%llx\n",MATMUL_COLS,env,sample,(unsigned long long)gotflags,(unsigned long long)flags); return 1;
        }
    }
    puts("48 full-array FPCR/FPSR matches");
    int x=exceptions(base); wrcr(origcr); wrsr(origsr); return x;
}
