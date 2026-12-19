#define _POSIX_C_SOURCE 200809L
#include <limits.h>
#include <sys/types.h>

#if !defined(SSIZE_MAX) || SSIZE_MAX != LONG_MAX
#error POSIX SSIZE_MAX must match the bundled signed long limit
#endif

_Static_assert(sizeof(ssize_t) == sizeof(long), "wrong signed size type");
_Static_assert(_POSIX_SSIZE_MAX == 32767, "missing POSIX minimum");

int main(void) {
    ssize_t limit = SSIZE_MAX;
    return limit <= 0 || (ssize_t)-1 >= limit;
}
