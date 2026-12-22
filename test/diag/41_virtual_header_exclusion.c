#include <sys/mman.h>
/* Sprint 980: madvise is a deliberate virtual-header exclusion; the call
 * must be a compile error, not a gnu89 implicit declaration silently
 * binding the host libc symbol. */
int main(void) {
    char x[4096];
    return madvise(x, sizeof x, 0);
}
