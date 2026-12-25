/* Sprint 1270: file-scope struct initializers kept null or compiler-side
 * pointers for compound-literal elements and conditional strings. Returns 0. */
#include <string.h>
static int x;
struct p { const char *s; int n; };
struct o { struct p in; int *ip; };
struct p a[] = {(struct p){"a", 1}, {"b", 2}};
struct p b[] = {{1 ? "t" : "f", 1}, {0 ? "x" : "y", 2}};
struct p c = {(1 ? "c" : "d"), 3};
const char *d[] = {1 ? "e" : "f", 0 ? "g" : "h"};
struct p g[2] = {[1] = (struct p){"l", 5}};
struct o h[] = {{(struct p){"m", 6}, &x}, (struct o){{"n", 7}, &x}};
int *j[] = {1 ? &x : 0, 0 ? &x : 0};
int main(void) {
    static struct p s[] = {(struct p){"s", 8}, {1 ? "u" : "v", 9}};
    if (strcmp(a[0].s, "a") || a[0].n != 1 || strcmp(a[1].s, "b")) return 1;
    if (strcmp(b[0].s, "t") || strcmp(b[1].s, "y") || b[1].n != 2) return 2;
    if (strcmp(c.s, "c") || strcmp(d[0], "e") || strcmp(d[1], "h")) return 3;
    if (g[0].s || strcmp(g[1].s, "l") || g[1].n != 5) return 4;
    if (strcmp(h[0].in.s, "m") || h[0].ip != &x || strcmp(h[1].in.s, "n") || h[1].ip != &x) return 5;
    if (j[0] != &x || j[1]) return 6;
    if (strcmp(s[0].s, "s") || strcmp(s[1].s, "u")) return 7;
    return 0;
}
