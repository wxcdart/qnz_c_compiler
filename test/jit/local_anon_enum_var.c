#include <stdio.h>

/* Sprint 781 (nginx): a block-scope inline enum definition with a
 * declarator registered the variable as a GLOBAL named `state` in
 * every TU (ngx_string.c and ngx_http_request.c both define one),
 * failing the link with multiple definition. It must be a local. */
static int f(void) {
    enum { sw_usual = 0, sw_quoted, sw_quoted_second } state;
    state = sw_quoted_second;
    return state;
}

static int g(void) {
    enum E { a = 0, b } state = b;
    return state;
}

int main(void) {
    if (f() != 2) return 1;
    if (g() != 1) return 2;
    printf("PASS: local_anon_enum_var\n");
    return 0;
}
