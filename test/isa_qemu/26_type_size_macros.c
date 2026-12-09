/* Predefined size macros and limits must match the target's real type sizes
 * (they were LP64 values on riscv32 and aarch32). */
#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
int main(void) {
    printf("%d %d %d %d %d\n", (int)sizeof(long), (int)sizeof(void *), (int)sizeof(size_t),
           (int)sizeof(ptrdiff_t), (int)sizeof(intptr_t));
    printf("%d %d %d %d\n", __SIZEOF_LONG__, __SIZEOF_POINTER__, __SIZEOF_SIZE_T__, __SIZEOF_PTRDIFF_T__);
    printf("%d %d\n", __SIZEOF_LONG__ == (int)sizeof(long), __SIZEOF_POINTER__ == (int)sizeof(void *));
    printf("%lx %lx %lx\n", (unsigned long)LONG_MAX, (unsigned long)ULONG_MAX, (unsigned long)SIZE_MAX);
    printf("%lx %lx\n", (unsigned long)INTPTR_MAX, (unsigned long)UINTPTR_MAX);
    printf("%lx %lx\n", (unsigned long)PTRDIFF_MAX, (unsigned long)(-(PTRDIFF_MIN + 1)));
    printf("%d %d\n", (int)sizeof(intmax_t), (int)sizeof(int64_t));
    return 0;
}
