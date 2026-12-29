/* `({ ...; l: x; })` has the value of x, with __label__ or a plain label. */
#include <stdio.h>

struct S { int a[2]; };

#define FIRST_OR(x) ({ __label__ done; int r = 0; if (x) { r = (x); goto done; } r = -1; done: r; })

int main(void) {
    int ok = 1;
#define CHECK(e) ((e) ? 1 : (printf("line %d failed\n", __LINE__), ok = 0))
    int a = ({ __label__ l; l: 1; });
    CHECK(a == 1);
    int b;
    b = ({ int x = 2; goto m; x = 9; k: m: x; });
    CHECK(b == 2);
    CHECK(FIRST_OR(5) == 5);
    int n = 0;
    CHECK(({ again: n++; if (n < 3) goto again; counted: n; }) == 3);
    __auto_type wide = ({ __label__ q; long long s = 7; q: s; });
    CHECK(sizeof wide == 8 && wide == 7);
    __auto_type rec = ({ __label__ t; struct S s = {{1, 2}}; t: s; });
    CHECK(rec.a[1] == 2);
    double d = ({ h: 2.5; });
    CHECK(d == 2.5 && sizeof(({ __label__ z; z: (char)1; })) == 1);
    int v = 0;
    ({ __label__ e; goto e; v = 5; e: ; });
    CHECK(v == 0);
    return !ok;
}
