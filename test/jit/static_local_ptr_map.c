#include <stdio.h>

/* Sprint 781 (nginx ngx_escape_uri): a static local pointer array
 * initialized with other static local arrays decayed to NULL because
 * the brace-initializer emitter only resolved globals. */
static int f(int t) {
    static int a[] = {10, 11};
    static int b[] = {20, 21};
    static int *map[] = {a, b};
    static int *addrs[] = {&a[1], &b[0]};
    return map[t][1] + *addrs[t];
}

int main(void) {
    if (f(0) != 11 + 11) return 1;
    if (f(1) != 21 + 20) return 2;
    printf("PASS: static_local_ptr_map\n");
    return 0;
}
