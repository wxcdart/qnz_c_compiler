/* Sprint 1608: native harness, compiled by the macOS runner's cc.
 *
 * dlopens the ZeroCC-built dylib named in argv[1], resolves the
 * exported function and data symbol, and checks both.  This is the
 * MH_DYLIB half of the native evidence; the executables need no
 * harness.
 */
#include <dlfcn.h>
#include <stdio.h>

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    void *handle = dlopen(argv[1], RTLD_NOW);
    if (!handle) {
        fprintf(stderr, "dlopen: %s\n", dlerror());
        return 1;
    }
    int (*add)(int, int) = (int (*)(int, int))dlsym(handle, "darwin_lib_add");
    int *counter = (int *)dlsym(handle, "darwin_lib_counter");
    if (!add || !counter) {
        fprintf(stderr, "dlsym: %s\n", dlerror());
        return 1;
    }
    int v = add(*counter, 2);
    printf("darwin-dylib counter=%d value=%d\n", *counter, v);
    if (dlclose(handle) != 0) return 1;
    return v == 42 ? 0 : 1;
}
