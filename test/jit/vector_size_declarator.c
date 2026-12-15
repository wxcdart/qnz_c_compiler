/* Sprint 569: direct vector_size declarator (trailing attribute),
 * global/local/parameter/member/array forms; typedef form already worked. */
#include <stdio.h>
#include <stddef.h>

int gv __attribute__((vector_size(16))) = {1, 2, 3, 4};
int ga[2] __attribute__((vector_size(16))) = {{1, 2, 3, 4}, {5, 6, 7, 8}};
struct S { char c; int v __attribute__((vector_size(16))); int x; };

static int f(int v __attribute__((vector_size(16)))) {
    return v[1] + (int)sizeof(v);
}

int main(void) {
    float lv __attribute__((vector_size(16))) = {1, 2, 3, 4};
    struct S s;
    s.v[2] = 7;
    s.x = 9;
    printf("%zu %d %d %d %f %zu %zu %d %d\n",
           sizeof(gv), gv[3], ga[1][2], f(gv), lv[1],
           sizeof(struct S), offsetof(struct S, v), s.v[2], s.x);
    return !(sizeof(gv) == 16 && gv[3] == 4 && ga[1][2] == 7 &&
             f(gv) == 18 && lv[1] == 2.0f && s.v[2] == 7 && s.x == 9);
}
