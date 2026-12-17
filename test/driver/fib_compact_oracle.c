#include <limits.h>
#include <stdio.h>

extern long long fib_abi_probe(int n);

static long long reference(int n) {
    if (n < 2) return n;
    long long a = 0, b = 1;
    for (int i = 2; i <= n; ++i) {
        long long next = a + b;
        a = b;
        b = next;
    }
    return b;
}

int main(void) {
    if (fib_abi_probe(INT_MIN) != INT_MIN) return 1;
    for (int n = -40; n <= 35; ++n) {
        if (fib_abi_probe(n) != reference(n)) return 2;
    }
    puts("compact fib: 77 numerical and SysV ABI probes ok");
    return 0;
}
