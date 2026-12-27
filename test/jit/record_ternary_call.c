/* Sprint 1332: a ?: between records returned by calls. */
int printf(const char *, ...);

#define REC(N) typedef struct { char a[N]; } R##N; \
    static R##N make##N(int s) { R##N v; for (int i = 0; i < N; i++) v.a[i] = (char)(s + i); return v; } \
    static int sum##N(R##N v) { int t = 0; for (int i = 0; i < N; i++) t += v.a[i]; return t; } \
    static R##N pick##N(int z) { return z ? make##N(1) : make##N(2); }
REC(1) REC(2) REC(3) REC(4) REC(5) REC(7) REC(8) REC(12) REC(16) REC(24)

typedef struct { float a, b; } F2;
typedef struct { double a; } D1;
static F2 mf(float s) { F2 v = { s, s + 1 }; return v; }
static D1 md(double s) { D1 v = { s }; return v; }
static float uf(F2 v) { return v.a * 10 + v.b; }
static double ud(D1 v) { return v.a; }

static volatile int yes = 1, no = 0;

/* 1 + 2 + ... for N elements starting at s */
#define WANT(N, s) ((N) * (s) + (N) * ((N) - 1) / 2)
#define CHECK(N) do { R##N l = make##N(3), r; \
    r = no ? make##N(1) : make##N(2); \
    if (sum##N(yes ? make##N(1) : make##N(2)) != WANT(N, 1) || sum##N(r) != WANT(N, 2) || \
        sum##N(yes ? make##N(1) : l) != WANT(N, 1) || sum##N(no ? make##N(1) : l) != WANT(N, 3) || \
        sum##N(yes ? l : make##N(2)) != WANT(N, 3) || sum##N(pick##N(no)) != WANT(N, 2) || \
        sum##N(yes ? (no ? l : make##N(4)) : l) != WANT(N, 4) || \
        (no ? make##N(1) : make##N(5)).a[0] != 5) { \
        printf("record ternary failed at size %d\n", N); return 1; } } while (0)

int main(void) {
    CHECK(1); CHECK(2); CHECK(3); CHECK(4); CHECK(5); CHECK(7); CHECK(8);
    CHECK(12); CHECK(16); CHECK(24);
    if (uf(yes ? mf(1) : mf(3)) != 12 || uf(no ? mf(1) : mf(3)) != 34 ||
        ud(yes ? md(5) : md(6)) != 5 || ud(no ? md(5) : md(6)) != 6) {
        printf("record ternary failed for floating records\n");
        return 2;
    }
    printf("record ternary: OK\n");
    return 0;
}
