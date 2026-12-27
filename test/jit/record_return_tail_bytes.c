/* Sprint 1322: a record returned through the hidden pointer keeps every byte,
 * including the 3, 5, 6 or 7 after the last whole word. */
typedef struct { char a[19]; } S19;
typedef struct { char a[23]; } S23;
typedef struct { char a, b, c; } M3;
typedef struct { char a, b, c, d, e, f, g; } M7;
#define MS __attribute__((ms_abi, noinline))

static S19 g19;
static S23 tab[2];
static const M3 k3 = {1, 2, 3};

static S19 from_global(void) { return g19; }
static S19 from_deref(const S19 *p) { return *p; }
static S19 from_local(const S19 *p) { S19 y = *p; return y; }
static S23 from_index(int i) { return tab[i]; }
MS static M3 ms_param(M3 x) { return x; }
MS static M3 ms_deref(const M3 *p) { return *p; }
MS static M7 ms_local(const M7 *p) { M7 y = *p; return y; }
MS static M7 ms_cond(const M7 *p, const M7 *q, int k) { return k ? *p : *q; }

int main(void) {
    for (int i = 0; i < 19; i++) g19.a[i] = (char)(i + 1);
    for (int i = 0; i < 23; i++) tab[1].a[i] = (char)(i + 1);
    M7 m = {1, 2, 3, 4, 5, 6, 7};
    if (from_global().a[18] != 19) return 1;
    if (from_deref(&g19).a[18] != 19) return 2;
    if (from_local(&g19).a[18] != 19) return 3;
    if (from_index(1).a[22] != 23) return 4;
    if (ms_param(k3).c != 3) return 5;
    if (ms_deref(&k3).c != 3) return 6;
    if (ms_local(&m).g != 7) return 7;
    if (ms_cond(&m, &m, 1).g != 7) return 8;
    return 0;
}
