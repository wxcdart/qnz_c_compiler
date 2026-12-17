/* Sprint 669: compare two signed 64-bit values without subtracting them. */
#include <limits.h>
#include <stdio.h>

__attribute__((noinline)) int compare_exact(const void *a, const void *b) {
    long long x = *(const long long *)a, y = *(const long long *)b;
    return x < y ? -1 : x > y;
}

__attribute__((noinline)) int compare_typed(const long long *a, const long long *b) {
    long long x = *a;
    long long y = *b;
    return x < y ? -1 : x > y;
}

__attribute__((noinline)) int compare_unsigned(const void *a, const void *b) {
    unsigned long long x = *(const unsigned long long *)a, y = *(const unsigned long long *)b;
    return x < y ? -1 : x > y;
}

__attribute__((noinline)) int compare_volatile(const void *a, const void *b) {
    long long x = *(const volatile long long *)a, y = *(const volatile long long *)b;
    return x < y ? -1 : x > y;
}

__attribute__((noinline)) int compare_alternate(const void *a, const void *b) {
    long long x = *(const long long *)a, y = *(const long long *)b;
    return x < y ? -7 : x > y;
}

__attribute__((noinline)) int compare_reversed(const void *a, const void *b) {
    long long x = *(const long long *)a, y = *(const long long *)b;
    return x < y ? -1 : y > x;
}

static int effects;

__attribute__((noinline)) const void *tick(const void *p) {
    ++effects;
    return p;
}

__attribute__((noinline)) int compare_effect(const void *a, const void *b) {
    long long x = *(const long long *)tick(a), y = *(const long long *)b;
    return x < y ? -1 : x > y;
}

int main(void) {
    long long data[] = {LLONG_MIN, LLONG_MIN + 1, -4294967297LL, -1, 0, 1, 4294967296LL, LLONG_MAX};
    unsigned long long u[] = {0, 4294967296ULL, ULLONG_MAX};
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 8; ++j) {
            int want = (i > j) - (i < j);
            if (compare_exact(&data[i], &data[j]) != want || compare_typed(&data[i], &data[j]) != want ||
                compare_volatile(&data[i], &data[j]) != want) return 1;
            if (compare_alternate(&data[i], &data[j]) != (i < j ? -7 : i > j) ||
                compare_reversed(&data[i], &data[j]) != (i < j ? -1 : 0)) return 2;
        }
    }
    if (compare_unsigned(u, u + 2) != -1 || compare_unsigned(u + 2, u) != 1 ||
        compare_unsigned(u + 1, u + 1) != 0) return 3;
    if (compare_effect(data + 7, data) != 1 || effects != 1) return 4;
    puts("signed comparator ok");
    return 0;
}
