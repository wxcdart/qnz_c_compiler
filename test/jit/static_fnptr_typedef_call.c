#include <stdio.h>

/* Sprint 1043 (OpenSSL providers/common/bio_prov.c): calling through
 * a static global of function-typedef pointer type is an indirect
 * call through the stored pointer, not a direct call to an extern
 * symbol named after the variable. */
typedef int fn_t(int);
static fn_t *handler;
static int add_one(int x) { return x + 1; }

int main(void) {
    int ok = handler == NULL;
    handler = add_one;
    ok = ok && handler(41) == 42;
    printf("%s\n", ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}
