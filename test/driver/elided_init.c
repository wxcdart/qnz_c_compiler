/* Sprint 1268: aggregate initializers with omitted braces. Returns 0. */
struct s { int a, b; };
struct n { struct s p; int q; };
struct t { char c[4]; int x; };
struct s g1[] = {1, 2, 3, 4, 5};
struct s g2[] = {1, {2}, 3};
struct s g3[2] = {1, {2}, 3};
int g4[][2] = {{1}, 2, 3, {4}};
struct n g5[] = {1, {2}, 3, {4, 5}, 6, 7};
struct t g6[] = {"ab", 1, "cd", 2};
char g7[][4] = {"ab", "cd", "e"};
static struct s pair(void) { struct s v = {1, 2}; return v; }
static int check(const struct s *b) { return b[0].a != 1 || b[0].b != 2 || b[1].a != 3 || b[1].b != 0; }
int main(void) {
    if (sizeof g1 != 24 || g1[2].a != 5 || sizeof g2 != 16 || check(g2) || check(g3)) return 1;
    if (sizeof g4 != 24 || g4[1][1] != 3 || g4[2][0] != 4) return 2;
    if (sizeof g5 != 36 || g5[1].p.a != 4 || g5[1].p.b != 5 || g5[1].q != 0 || g5[2].p.a != 6 || g5[2].p.b != 7) return 3;
    if (sizeof g6 != 16 || g6[1].x != 2 || g6[1].c[0] != 'c') return 4;
    if (sizeof g7 != 12 || g7[2][0] != 'e') return 5;
    int k = 7, a[2][2] = {1, {2}, 3};
    struct s v = {1, 2}, *p = &v;
    struct s b1[2] = {1, {2}, 3};
    struct s b2[2] = {v.a, v.b, v.a + 2};
    struct s b3[] = {p->a, p->b, 3};
    struct s b4[2] = {k, {k}, k};
    static struct s b5[] = {1, {2}, 3};
    if (check(b1) || sizeof b3 != 16 || check(b3) || check(b5) || sizeof b5 != 16) return 6;
    if (b2[0].a != 1 || b2[0].b != 2 || b2[1].a != 3 || b4[0].b != 7 || b4[1].a != 7) return 7;
    if (a[0][1] != 2 || a[1][0] != 3) return 8;
    struct s b6[] = {pair(), {3}};
    if (sizeof b6 != 16 || check(b6)) return 9;
    return 0;
}
