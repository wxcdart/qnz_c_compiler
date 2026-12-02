/* Regression: auto-vectorized conditional negate (`c[i] < 0 ? -b[i] : b[i]`,
 * abs, and friends).
 *  1. The negated arm was never vectorized (scalar NEG on a stale temp) and
 *     the select silently used the zero vector for it.
 *  2. With AVX2/AVX-512 the loop was widened to 256/512 bits but compared
 *     and selected with the 128-bit ops, so only the low 4 lanes were right.
 * The check loops have early exits so they stay scalar. Exit code 0. */
#define N 64
int a[N], b[N], c[N];
float fa[N], fb[N];

static int check_int(int mode) {
    for (int i = 0; i < N; i++) {
        int want;
        if (mode == 0) want = c[i] < 0 ? -b[i] : b[i];
        else if (mode == 1) want = b[i] < 0 ? -b[i] : b[i];
        else want = c[i] > 1 ? b[i] : -b[i];
        if (a[i] != want) return 1;
    }
    return 0;
}

int main(void) {
    for (int i = 0; i < N; i++) {
        b[i] = (i % 3) - 1 + i * ((i & 1) ? -1 : 1);
        c[i] = i % 5 - 2;
        fb[i] = (float)((i % 7) - 3);
    }
    for (int i = 0; i < N; i++) a[i] = c[i] < 0 ? -b[i] : b[i];
    if (check_int(0)) return 1;
    for (int i = 0; i < N; i++) a[i] = b[i] < 0 ? -b[i] : b[i];
    if (check_int(1)) return 2;
    for (int i = 0; i < N; i++) a[i] = c[i] > 1 ? b[i] : -b[i];
    if (check_int(2)) return 3;
    for (int i = 0; i < N; i++) fa[i] = c[i] > 0 ? -fb[i] : fb[i];
    for (int i = 0; i < N; i++) {
        float want = c[i] > 0 ? -fb[i] : fb[i];
        if (fa[i] != want) return 4;
    }
    return 0;
}
