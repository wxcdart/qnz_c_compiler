/* Sprint 1531: sizeof through a pointer declared between a block-scope
 * `struct F;` and its definition returned 0. */
#include <stdio.h>

int main(void) {
    struct F;
    struct F *q;
    union U;
    union U *u;
    struct F { int x; int y; } f = {1, 2};
    union U { char c; long long l; } v = {0};
    enum { N = sizeof(*q) };
    int bad = 0;
    q = &f;
    u = &v;
    if (sizeof(*q) != sizeof f) bad |= 1;
    if (sizeof q[0] != sizeof f) bad |= 2;
    if (N != sizeof f) bad |= 4;
    if (_Alignof(*q) != _Alignof(struct F)) bad |= 8;
    if (_Alignof q[0] != _Alignof(struct F)) bad |= 64;
    if (sizeof(*u) != sizeof v) bad |= 16;
    if (q->y != 2) bad |= 32;
    if (bad) printf("FAIL: %d\n", bad);
    else printf("ok\n");
    return bad;
}
