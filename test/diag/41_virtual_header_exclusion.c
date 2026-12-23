#include <dlfcn.h>
/* Sprint 980: dlinfo is a deliberate virtual-header exclusion; the call
 * must be a compile error, not a gnu89 implicit declaration silently
 * binding the host libc symbol.  (Sprint 1043 declared the former
 * sys/mman.h exclusions, so this case moved to dlinfo.) */
int main(void) {
    return dlinfo(0, 0, 0);
}
