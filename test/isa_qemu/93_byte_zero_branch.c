/* Sprint 668: test the loaded byte directly when its boolean dies. */
#include <stdio.h>

__attribute__((noinline)) int count_unmarked(const unsigned char *p, int n) {
    int count = 0;
    for (int i = 0; i < n; ++i) {
        if (!p[i]) ++count;
    }
    return count;
}

__attribute__((noinline)) int until_marked(const volatile unsigned char *p) {
    int i = -1;
    do { ++i; } while (!p[i]);
    return i;
}

__attribute__((noinline)) int keep_boolean(const unsigned char *p, volatile int *out) {
    int unmarked = !*p;
    if (unmarked) *out = 17;
    return unmarked;
}

__attribute__((noinline)) int count_primes(unsigned char *marks, long n) {
    int count = 0;
    for (long i = 2; i <= n; ++i) {
        if (!marks[i]) {
            ++count;
            for (long j = i * i; j <= n; j += i) marks[j] = 1;
        }
    }
    return count;
}

int main(void) {
    unsigned char p[] = {0, 0, 255, 128, 1, 0};
    unsigned char marks[1025] = {0};
    volatile int w = 0;
    if (count_unmarked(p, 6) != 3 || count_unmarked(NULL, -1) || count_unmarked(NULL, 0)) return 1;
    if (until_marked(p) != 2 || until_marked(p + 2) != 0) return 2;
    if (keep_boolean(p + 2, &w) || w != 0 || keep_boolean(p, &w) != 1 || w != 17) return 3;
    if (count_primes(marks, 1024) != 172 || marks[1023] != 1 || marks[1021] != 0) return 4;
    puts("byte branches ok");
    return 0;
}
