/* Sprint 1511: sys/types.h constants have musl's values. */
#define _GNU_SOURCE
#include <stdio.h>
#include <sys/types.h>

int main(void) {
    printf("%lld\n", (long long)(BIG_ENDIAN));
    printf("%lld\n", (long long)(BYTE_ORDER));
    printf("%lld\n", (long long)(LITTLE_ENDIAN));
    printf("%lld\n", (long long)(PDP_ENDIAN));
    return 0;
}
