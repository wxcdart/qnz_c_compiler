/* Sprint 541: preserve both integer complex halves in GP and overflow slots. */
#include <stdarg.h>
#include <stdio.h>

__attribute__((noinline)) static int check_packed(int count, ...) {
    va_list ap;
    va_start(ap, count);
    for (int i = 0; i < count; ++i) {
        _Complex int z = va_arg(ap, _Complex int);
        if (__real__ z != -3 || __imag__ z != 5) {
            printf("index %d: real %d, imag %d\n", i, __real__ z, __imag__ z);
            va_end(ap);
            return 1;
        }
    }
    int tail = va_arg(ap, int);
    va_end(ap);
    if (tail != 1234) {
        printf("tail %d\n", tail);
        return 2;
    }
    return 0;
}

int main(void) {
    _Complex int z = -3 + 5i;
    int rc = check_packed(2, z, z, 1234);
    if (rc) return rc;
    return check_packed(10, z, z, z, z, z, z, z, z, z, z, 1234);
}
