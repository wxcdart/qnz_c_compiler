/* GNU `a ?: b` yields a when it is non-zero and evaluates a once. */
#include <stdio.h>
#include <string.h>

static int calls;
static int fail;

static int ci(int v) { calls++; return v; }
long long cl(long long v);
long long cl(long long v) { calls++; return v; }
static const char *cp(const char *v) { calls++; return v; }
static double cd(double v) { calls++; return v; }
static float cf(float v) { calls++; return v; }
static long double cld(long double v) { calls++; return v; }
static unsigned char cc(unsigned char v) { calls++; return v; }

/* One expression, its value, and how many calls it makes. */
#define CHECK(cond, n) do { \
    calls = 0; \
    if (!(cond) || calls != (n)) { printf("line %d calls %d\n", __LINE__, calls); fail = 1; } \
} while (0)

int main(void) {
    long zl = 0;
    int m = 5, k = 0, j;
    char a[] = "h";
    char *p = a, *nul = 0;
    long double lz = 0, lt = 2;

    CHECK((zl ?: 7L) == 7, 0);
    CHECK((3 ?: 4) == 3 && (m ?: 9) == 5, 0);
    j = k++ ?: 8;
    CHECK(j == 8 && k == 1, 0);
    CHECK((ci(0) ?: 2) == 2, 1);
    CHECK((ci(3) ?: 4) == 3, 1);
    CHECK((cl(0) ?: 5LL) == 5, 1);
    CHECK((cl(1LL << 40) ?: 6) == (1LL << 40), 1);
    CHECK((ci(0) ?: 1LL << 35) == (1LL << 35), 1);
    CHECK((ci(-2) ?: 1LL << 35) == -2, 1);
    CHECK(strcmp(cp(0) ?: "z", "z") == 0, 1);
    CHECK(strcmp(cp("w") ?: "z", "w") == 0, 1);
    const char *s = "x" ?: "y";
    CHECK(strcmp(s, "x") == 0 && strcmp("q" ?: s, "q") == 0, 0);
    CHECK((nul ?: p) == p && (a ?: p) == a && (nul ?: a) == a, 0);
    CHECK((cd(0) ?: 2.5) == 2.5, 1);
    CHECK((cd(1.5) ?: 4) == 1.5, 1);
    CHECK((cd(-0.0) ?: 3) == 3, 1);
    CHECK((cf(0.25f) ?: 2.5) == 0.25, 1);
    CHECK((ci(0) ?: 1.5) == 1.5, 1);
    CHECK((ci(7) ?: 1.5) == 7.0, 1);
    CHECK((lt ?: 9) == 2 && (lz ?: 7) == 7, 0);
    CHECK((cld(0) ?: 3.25L) == 3.25L, 1);
    CHECK((cld(1.5L) ?: 9) == 1.5L, 1);
    CHECK((ci(4) ?: 9.5L) == 4, 1);
    CHECK((cc(0) ?: -1) == -1, 1);
    CHECK((cc(200) ?: -1) == 200, 1);
    CHECK((unsigned)(ci(0) ?: 0xffffffffu) == 0xffffffffu, 1);
    CHECK(((ci(0) ?: ci(0)) ?: ci(6)) == 6, 3);
    CHECK((ci(0) ?: ci(0) ?: 11) == 11, 2);
    CHECK((ci(12) ?: ci(13)) == 12, 1);
    CHECK((ci(0) ?: ci(1)) && !(m < 0 ?: 0), 2);
    CHECK(((m > 2) ?: 7) == 1, 0);
    CHECK(*(&m ?: &k) == 5, 0);
    struct S { int v; } st = {4}, *sp = &st;
    CHECK((sp ?: 0)->v == 4, 0);
    if (!fail)
        puts("ok");
    return fail;
}
