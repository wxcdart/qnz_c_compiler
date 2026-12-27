/* Sprint 1066: every file-scope declarator in a list is dispatched by its
 * own shape (C99 6.7.5), and inline-struct pointer declarators take static
 * addresses.  Returns the number of the first failed check. */
typedef int *IntPtr;
struct V { int x; } val = {7};
struct S { int a, b; } s1 = {1, 2}, *sp = &s1, **spp = &sp, *const cp = &s1,
    sarr[2] = {{3, 4}, {5, 6}}, *ap = &sarr[1], *np = 0;
struct C { int b; } *c1 = (void *)&val, *c2 = (struct C *)&val;
struct U { char t[4]; } *u1 = ((struct U *)"hey"), *u2 = "yo";
struct W { int a; } warr[3] = {{1}, {2}, {3}}, *w1 = warr, *w2 = warr + 2, *w3 = &warr[1];

static int seven(void) { return 7; }
int *(*a)(void), b = 3;
int grid[2][3] = {{1, 2, 3}, {4, 5, 6}};
int (*pa)[3] = grid, *pe = &grid[1][2], (*pb)[3] = &grid[1];
int z, (*pc)[3] = grid + 1;
int arr[3] = {10, 11, 12}, (*pd)[3];
int (*pf)[3], arr2[3] = {20, 21, 22};
static int x = 4, (*fp)(void) = seven, st[3] = {1, 2, 3}, *stp = &st[2];
int r = 1, fn3(int), tail = 5;
int fn3(int v) { return v + 1; }
int (*tbl[2])(void) = {seven, seven}, n2[] = {1, 2, 3, 4}, n3 = 6;

/* `extern` lists: no declarator inherits the previous one's shape. */
extern int (*efp)(void), ex, *ep, earr[];
extern int *(*g1)(void), g2, *g3;
extern IntPtr ta, tb, (*tf)(void);
extern int plain, (*pfn)(int), *(tailp);

static int extern_sizes(void) {
    return sizeof ex == sizeof(int) && sizeof ep == sizeof(void *) &&
           sizeof g2 == sizeof(int) && sizeof g3 == sizeof(void *) &&
           sizeof tb == sizeof(void *) && sizeof plain == sizeof(int);
}

int (*efp)(void) = seven, ex = 2, *ep = &ex, earr[2] = {5, 6};
int *(*g1)(void), g2 = 3, *g3 = &g2;
int *ta, *tb = &ex, *(*tf)(void);
int plain = 4, (*pfn)(int) = fn3, *(tailp) = &plain;

#define CHECK(n, e) do { if (!(e)) return (n); } while (0)

int main(void) {
    CHECK(1, sp->b == 2 && (*spp)->a == 1 && cp->b == 2 && ap->a == 5 && np == 0);
    CHECK(2, c1->b == 7 && c2->b == 7);
    CHECK(3, u1->t[0] == 'h' && u2->t[0] == 'y');
    CHECK(4, w1->a == 1 && w2->a == 3 && w3->a == 2);
    CHECK(5, sizeof b == sizeof(int) && b == 3);
    CHECK(6, pa[1][0] == 4 && *pe == 6 && pb[0][1] == 5 && pc[0][2] == 6 && z == 0);
    pd = &arr;
    pf = &arr2;
    CHECK(7, (*pd)[2] == 12 && (*pf)[1] == 21 && sizeof pd == sizeof(void *) &&
             sizeof *pd == 3 * sizeof(int));
    CHECK(8, x == 4 && fp() == 7 && *stp == 3);
    CHECK(9, r == 1 && fn3(r) == 2 && tail == 5);
    CHECK(10, tbl[1]() == 7 && sizeof n2 == 4 * sizeof(int) && n3 == 6 &&
              sizeof tbl == 2 * sizeof(void *));
    CHECK(11, extern_sizes());
    CHECK(12, efp() == 7 && *ep + earr[1] == 8 && *g3 == 3 && *tb == 2 &&
              *tailp == 4 && pfn(plain) == 5);
    return 0;
}
