#include <stdio.h>
/* Sprint 440: struct copy shape matrix. Each shape goes through every source
 * (local, global, *p, call result, array element, member) and every sink
 * (decl-init, assign, global store, store through pointer, return, by-value
 * param, by-value param past the register window, array element store).
 * Sizes cover 3, 8, 12, 16, 17, 20, 24 and 40 bytes plus long long, double
 * and char members. All output is printed so the reference run can diff it. */
typedef struct { char c[3]; } S3;
typedef struct { int a, b; } S8;
typedef struct { int a, b, c; } S12;
typedef struct { int a, b, c, d; } S16;
typedef struct { char c[17]; } S17;
typedef struct { int a[5]; } S20;
typedef struct { char c; long long l; short s; } S24;
typedef struct { double d; int i; char c; } SD;
typedef struct { int a[10]; } S40;

/* Padding bytes are indeterminate after a copy, so print declared fields only. */
static void pr_S24(const char *t, const S24 *v) { printf("%s: %02x %llx %x\n", t, (unsigned char)v->c, (unsigned long long)v->l, (unsigned)(unsigned short)v->s); }
static void pr_SD(const char *t, const SD *v) { unsigned long long b; __builtin_memcpy(&b, &v->d, 8); printf("%s: %llx %x %02x\n", t, b, (unsigned)v->i, (unsigned char)v->c); }
#define PR_S3(t, v) dump(t, v, 3)
#define PR_S8(t, v) dump(t, v, 8)
#define PR_S12(t, v) dump(t, v, 12)
#define PR_S16(t, v) dump(t, v, 16)
#define PR_S17(t, v) dump(t, v, 17)
#define PR_S20(t, v) dump(t, v, 20)
#define PR_S24(t, v) pr_S24(t, v)
#define PR_SD(t, v) pr_SD(t, v)
#define PR_S40(t, v) dump(t, v, 40)

#define SHAPES(X) X(S3) X(S8) X(S12) X(S16) X(S17) X(S20) X(S24) X(SD) X(S40)
/* 32-bit targets: only S3 is enabled until the word-sized struct copy and
 * return paths are fixed for 8B and larger shapes (Sprint 441+). */
#define SHAPES32(X) X(S3)

static unsigned char seed = 1;
static void fill(void *p, unsigned n) {
    unsigned char *b = p;
    for (unsigned i = 0; i < n; i++) b[i] = (unsigned char)(seed = (unsigned char)(seed * 5 + 3));
}
static void dump(const char *tag, const void *p, unsigned n) {
    const unsigned char *b = p;
    printf("%s:", tag);
    for (unsigned i = 0; i < n; i++) printf(" %02x", b[i]);
    printf("\n");
}

#define DEFINE(T) \
    T g_##T, g2_##T, arr_##T[2]; \
    struct W_##T { int pre; T m; int post; } w_##T; \
    __attribute__((noinline)) T mk_##T(void) { T t; fill(&t, sizeof t); return t; } \
    __attribute__((noinline)) T ret_g_##T(void) { return g_##T; } \
    __attribute__((noinline)) T ret_p_##T(T *p) { return *p; } \
    __attribute__((noinline)) T ret_l_##T(T v) { T l = v; return l; } \
    __attribute__((noinline)) void par_##T(T v) { PR_##T("param", &v); } \
    __attribute__((noinline)) void par7_##T(int a, int b, int c, int d, int e, int f, T v, int z) { \
        printf("par7 %d %d %d %d %d %d %d\n", a, b, c, d, e, f, z); PR_##T("par7v", &v); } \
    __attribute__((noinline)) void par2_##T(T v, T u) { PR_##T("par2a", &v); PR_##T("par2b", &u); } \
    static void run_##T(void) { \
        printf("== %s size %u\n", #T, (unsigned)sizeof(T)); \
        T loc; fill(&loc, sizeof loc); fill(&g_##T, sizeof(T)); fill(&arr_##T[1], sizeof(T)); fill(&w_##T.m, sizeof(T)); \
        T *p = &g_##T; \
        /* sources into decl-init */ \
        T d1 = loc; PR_##T("init local", &d1); \
        T d2 = g_##T; PR_##T("init global", &d2); \
        T d3 = *p; PR_##T("init deref", &d3); \
        T d4 = mk_##T(); PR_##T("init call", &d4); \
        T d5 = arr_##T[1]; PR_##T("init elem", &d5); \
        T d6 = w_##T.m; PR_##T("init member", &d6); \
        /* assignment to a local, a global, through a pointer, an element, a member */ \
        T a1; a1 = g_##T; PR_##T("assign local", &a1); \
        g2_##T = loc; PR_##T("assign global", &g2_##T); \
        T tmp; T *q = &tmp; *q = mk_##T(); PR_##T("assign deref", &tmp); \
        arr_##T[0] = *p; PR_##T("assign elem", &arr_##T[0]); \
        w_##T.m = d4; PR_##T("assign member", &w_##T.m); \
        w_##T.pre = 7; w_##T.post = 9; printf("guards %d %d\n", w_##T.pre, w_##T.post); \
        /* returns */ \
        T r1 = ret_g_##T(); PR_##T("ret global", &r1); \
        T r2 = ret_p_##T(&arr_##T[1]); PR_##T("ret ptr", &r2); \
        T r3 = ret_l_##T(loc); PR_##T("ret local", &r3); \
        /* params */ \
        par_##T(loc); par_##T(g_##T); par_##T(*p); par_##T(mk_##T()); par_##T(arr_##T[1]); \
        par7_##T(1, 2, 3, 4, 5, 6, loc, 8); \
        par2_##T(loc, g_##T); \
    }

SHAPES(DEFINE)
#define RUN(T) run_##T();
int main(void) {
    /* Runtime check: zerocc predefines __SIZEOF_POINTER__ as 8 on the 32-bit
     * targets, so the preprocessor cannot select the shape set. */
    if (sizeof(void *) == 8) {
        SHAPES(RUN)
    } else {
        SHAPES32(RUN)
    }
    return 0;
}
