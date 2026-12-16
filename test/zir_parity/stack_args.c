#include <stdio.h>
static long long mix(long long a0, double a1, signed char a2, float a3, long long a4, double a5, short a6, double a7, long long a8, float a9, long long a10, double a11, int a12, double a13, long long a14, double a15, long long a16, double a17) {
    return (long long)a0 * 1 + (long long)a1 * 2 + (long long)a2 * 3 + (long long)a3 * 4 + (long long)a4 * 5 + (long long)a5 * 6 + (long long)a6 * 7 + (long long)a7 * 8 + (long long)a8 * 9 + (long long)a9 * 10 + (long long)a10 * 11 + (long long)a11 * 12 + (long long)a12 * 13 + (long long)a13 * 14 + (long long)a14 * 15 + (long long)a15 * 16 + (long long)a16 * 17 + (long long)a17 * 18;
}
int main(void) {
    long long r = mix(11, 2.0, 3, 4.0, 5, 6.0, 7, 8.0, 9, 10.0, 12, 13.0, 14, 15.0, 16, 17.0, 18, 19.0);
    printf("stack_args=%lld\n", r);
    return r == 2235 ? 0 : 1;
}
