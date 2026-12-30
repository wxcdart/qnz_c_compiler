/* Values the built-in headers got wrong (Sprint 1454). */
#define _GNU_SOURCE 1
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

int main(void) {
    volatile long x = -100000L;
    volatile long long y = -5000000000LL;

    if (S_IRWXU != (S_IRUSR | S_IWUSR | S_IXUSR))
        return 1;
    if (_Generic(labs(x), long: 1, default: 0) != 1)
        return 2;
    if (_Generic(llabs(y), long long: 1, default: 0) != 1)
        return 3;
    if (labs(x) != 100000L || llabs(y) * 2 != 10000000000LL)
        return 4;
#if defined(__aarch64__)
    if (MINSIGSTKSZ < 6144 || SIGSTKSZ < 12288)
        return 5;
#endif
    printf("virtual_header_values: ok\n");
    return 0;
}
