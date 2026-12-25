/* Sprint 1269: file-scope brace-elided lists put addresses into the pointer
 * members (they were dropped and left null). Returns 0. */
#include <string.h>
static int g, arr[4];
static void k(void) {}
struct p { int n; const char *s; int *ip; void (*f)(void); };
struct p a[] = {1, "ab", &g, k, 2, "cd", arr, &k};
struct p d[4] = {[1] = 5, "x"};
struct q { const char *s; int n; } q[] = {"ab", 1, "cd", 2};
const char *e[][2] = {"a", "b", "c", "d"};
struct m { const char *s[2]; int z; } m[] = {"a", "b", 1, "c", "d", 2};
struct w { union { const char *s; long l; } u; int z; } w[] = {"u1", 1, "u2", 2};
struct i { int *ip; int n; } x[] = {arr + 1, 3, &arr[2], 4};
int main(void) {
    if (sizeof a != 2 * sizeof a[0] || strcmp(a[1].s, "cd") || a[0].ip != &g || a[1].ip != arr) return 1;
    if (a[0].f != k || a[1].f != k || a[1].n != 2) return 2;
    if (d[1].n != 5 || strcmp(d[1].s, "x") || d[1].ip || d[2].n != 0) return 3;
    if (sizeof q != 2 * sizeof q[0] || strcmp(q[0].s, "ab") || strcmp(q[1].s, "cd") || q[1].n != 2) return 4;
    if (strcmp(e[0][0], "a") || strcmp(e[1][1], "d")) return 5;
    if (strcmp(m[1].s[1], "d") || m[1].z != 2 || m[0].z != 1) return 6;
    if (strcmp(w[0].u.s, "u1") || strcmp(w[1].u.s, "u2") || w[0].z != 1 || w[1].z != 2) return 7;
    if (sizeof x != 2 * sizeof x[0] || x[0].ip != arr + 1 || x[1].ip != arr + 2 || x[1].n != 4) return 8;
    return 0;
}
