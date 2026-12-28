/* PE object and multi-object linking (Sprint 1364).  Names that are prefixes
 * of earlier ones, an eight-byte name, static initializers holding addresses,
 * const and zero-initialized globals, and a static name shared with pe_link_b. */
int printf(const char *fmt, ...);
int puts(const char *s);
int other(int);

int g = 5, gg = 9;
const int cg = 3;
int bz[5000];
int tab[3] = {1, 2, 3};
int *pt = &tab[2];
int *pb = &bz[2];
const char *text = "hey";
int (*pp)(const char *) = puts;

static int helper(int a) { return a + 1; }
int add2(int a) { return a + 2; }
int add(int a) { return a + 100; }
int abcdefgh(int a) { return a * 3; }
int (*fp)(int) = add;

int main(void) {
    int (*lp)(int) = helper;
    int (*sp)(const char *) = puts;
    bz[2] = 7;
    printf("%d %d %d %d %d %d\n", helper(1), add(1), add2(1), abcdefgh(2), other(1), fp(1));
    printf("%d %d %d %d %d %d\n", lp(2), g, gg + cg, *pt, tab[1], *pb);
    pp(text);
    sp(text);
    return 0;
}
