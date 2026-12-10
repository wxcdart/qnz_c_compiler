/* Positive zero-based fills/copies and negative iteration/alias cases. */
#include <stdio.h>

static unsigned char a[4096], b[4096];
static int wide[512];

__attribute__((noinline)) int fixed_fill(int add) {
    int i;
    for (i = 0; i < 4096; ++i) a[i] = 23;
    return i + add;
}

__attribute__((noinline)) void fixed_copy(void) {
    for (int i = 0; i < 4096; ++i) b[i] = a[i];
}

__attribute__((noinline)) void fixed_scatter(void) {
    for (int i = 0; i < 512; ++i) a[2 * i] = 46;
}

__attribute__((noinline)) void fixed_overlap(void) {
    for (int i = 0; i < 1536; ++i) a[i + 1] = a[i];
}

__attribute__((noinline)) void fill(int n) {
    for (int i = 0; i < n; ++i) a[i] = 5;
}

__attribute__((noinline)) void copy(int n) {
    for (int i = 0; i < n; ++i) b[i] = a[i];
}

__attribute__((noinline)) int final_counter(int n) {
    int i;
    for (i = 0; i < n; ++i) a[i] = 8;
    return i;
}

__attribute__((noinline)) int offset_limit(int n) {
    int i;
    for (i = 2; i <= n; ++i) a[i] = 11;
    return i;
}

__attribute__((noinline)) int changed_bound(int n) {
    int i;
    for (i = 0; i < n; ++i) { wide[i] = 33; --n; }
    return i + 100 * n;
}

__attribute__((noinline)) void stride(int n, int k) {
    for (int i = 0; i < n; i = i + k + 1) b[i] = 7;
}

__attribute__((noinline)) void scatter(int n) {
    for (int i = 0; i < n; ++i) b[4 * i] = 31;
}

__attribute__((noinline)) void overlap(unsigned char *d, const unsigned char *s, int n) {
    for (int i = 0; i < n; ++i) d[i] = s[i];
}

int main(void) {
    int end = fixed_fill(7);
    fixed_copy();
    for (int i = 0; i < 4096; ++i) {
        if (b[i] != 23) return 1;
    }
    fixed_scatter();
    a[0] = 59;
    fixed_overlap();
    printf("%d | %d %d %d %d\n", end, b[0], a[1536], a[1537], a[4095]);
    fill(1000);
    copy(1000);
    int zero = final_counter(0), negative = final_counter(-9), done = final_counter(1000);
    int lim = offset_limit(6), bound = changed_bound(10);
    stride(1000, 2);
    scatter(10);
    a[0] = 47;
    overlap(a + 1, a, 16);
    printf("%d %d %d | %d %d | %d %d %d %d %d %d %d\n",
           zero, negative, done, lim, bound, b[1], b[4], b[9], b[777], a[16], a[17], wide[4]);
    return 0;
}
