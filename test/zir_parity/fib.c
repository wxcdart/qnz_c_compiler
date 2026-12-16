#include <stdio.h>

static long long fib(long long n) {
    if (n <= 1) return n;
    return fib(n - 1) + fib(n - 2);
}

long long counter = 6765;

int main(void) {
    if (fib(20) != counter) return 1;
    puts("fib(20) = 6765");
    return 0;
}
