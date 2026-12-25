/* Sprint 1246: initializers write ext80 parts of x86-64 `_Complex long double`. */
#if defined(__x86_64__)
typedef _Complex long double C;
struct s { C l, m; int b; };
union u { C l; int b; };
static struct s g = { 1, 2.5L, 3 }, gd = { .b = 4, .m = 7, .l = 1.5 };
static C ga[2] = { 1, 2 };
static union u gu = { 5 };
struct t { char tag; C m, a[2]; int end; }; /* typedef'd members are two full parts */
_Static_assert(sizeof(struct t) == 128 && __builtin_offsetof(struct t, end) == 112, "typedef member layout");
static struct t gt = { 1, 2, { 3, 4 }, 5 };
static int is(const C *p, long double re, long double im) { return __real__ *p == re && __imag__ *p == im; }
int main(void) {
    double x = 5;
    C c = 3, a = {3}, b = {3.0L}, ic;
    struct s l = { 1, 2, 3 }, lv = { c, c, 2 }, lr = { x, x + 1, 2 }, ld = { .b = 2, .l = 1 }, k = (struct s){ 1, 2, 3 };
    C la[2] = { 1, 2 }, lar[2] = { x, x };
    static C sa[2] = { 8, 9 };
    union u u = { 6 };
    _Complex int ci = 1 + 2i;
    ic = 1 + 2i;
    if (!is(&g.l, 1, 0) || !is(&g.m, 2.5L, 0) || g.b != 3) return 1;
    if (!is(&gd.l, 1.5L, 0) || !is(&gd.m, 7, 0) || !is(&ga[0], 1, 0) || !is(&ga[1], 2, 0) || !is(&gu.l, 5, 0)) return 2;
    if (!is(&a, 3, 0) || !is(&b, 3, 0)) return 3;
    if (!is(&l.l, 1, 0) || !is(&l.m, 2, 0) || !is(&lv.l, 3, 0) || !is(&lv.m, 3, 0)) return 4;
    if (!is(&lr.l, 5, 0) || !is(&lr.m, 6, 0) || !is(&ld.l, 1, 0) || !is(&k.m, 2, 0)) return 5;
    if (!is(&la[0], 1, 0) || !is(&la[1], 2, 0)) return 6;
    if (!is(&lar[1], 5, 0) || !is(&sa[1], 9, 0) || !is(&u.l, 6, 0)) return 7;
    if (!is(&ic, 1, 2)) return 8;
    ic = ci; ic += ci;
    if (!is(&ic, 2, 4)) return 9;
    struct t t = gt, *p = &t;
    if (!is(&p->m, 2, 0) || !is(&p->a[0], 3, 0) || !is(&p->a[1], 4, 0) || p->end != 5 || __real__ t.m != 2) return 10;
    return 0;
}
#else
int main(void) { return 0; }
#endif
