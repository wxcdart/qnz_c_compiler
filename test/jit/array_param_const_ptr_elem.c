#include <stdio.h>

/* Sprint 778 (Lua luaL_checkoption callers): an array parameter whose
 * element is a const-qualified pointer (`const char *const lst[]`)
 * put the star qualifier on the decay pointer instead of the element
 * pointer, so semantic call checking rejected the matching
 * `static const char *const opts[]` argument in a declaration
 * initializer. */
static int checkopt(int arg, const char *def, const char *const lst[]) {
    (void)def;
    return lst[arg][0];
}

static int pick(void) {
    static const char *const opts[] = {"stop", "restart", "collect", 0};
    int o = checkopt(2, "collect", opts);
    return o;
}

int main(void) {
    if (pick() != 'c') {
        fprintf(stderr, "FAIL: pick()=%d\n", pick());
        return 1;
    }
    printf("PASS: array_param_const_ptr_elem\n");
    return 0;
}
