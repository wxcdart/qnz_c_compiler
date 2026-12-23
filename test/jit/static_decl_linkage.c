#include <stdio.h>

/* Sprint 1043 (OpenSSL curve448): C99 6.2.2p4 - a bare definition
 * inherits internal linkage from a visible prior static declaration.
 * The AOT object must carry these as local symbols; external linkage
 * collided across TUs at the legacy provider link. */
static inline int add_one(int x);
int add_one(int x) { return x + 1; }

static int add_two(int x);
int add_two(int x) { return x + 2; }

int main(void) {
    int ok = add_one(1) == 2 && add_two(1) == 3;
    printf("%s\n", ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}
