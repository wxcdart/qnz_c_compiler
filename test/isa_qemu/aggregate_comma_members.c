/* Sprint 1245: every declarator after a struct, union or enum specifier has
 * its own stars, bounds and function type. */
#include <stddef.h>
struct in { int a; char b; }; enum e { E1, E2 };
struct s { struct in a, x[3], *p, **pp, *ap[2], m[2][3], (*f)(int), *(*g)(void); const struct in *cp, ci; enum e en, ea[4], *ep; union uu { int i; char c[9]; } u, ua[2], *up; struct in bf1, bf2; struct in *const k, z; char end; } s;
static struct in mk(int v) { struct in r = { v, 'x' }; return r; }
static struct in gi = { 41, 'q' };
static struct in *gp(void) { return &gi; }
#define IS(e,t) _Static_assert(_Generic(e, t:1, default:0), #e)
IS(s.pp, struct in **); IS(s.x, struct in *); IS(s.ap[0], struct in *); IS(s.m[1], struct in *); IS(s.cp, const struct in *); IS(s.ea, enum e *); IS(s.ua, union uu *); IS(s.f, struct in (*)(int)); IS(s.g, struct in *(*)(void));
/* The same members declared one per line give the reference layout. */
struct one { struct in a; struct in x[3]; struct in *p; struct in **pp; struct in *ap[2]; struct in m[2][3]; struct in (*f)(int); struct in *(*g)(void); const struct in *cp; const struct in ci; enum e en; enum e ea[4]; enum e *ep; union uu u; union uu ua[2]; union uu *up; struct in bf1; struct in bf2; struct in *const k; struct in z; char end; };
#define AT(n) _Static_assert(offsetof(struct s, n) == offsetof(struct one, n) && sizeof(((struct s *)0)->n) == sizeof(((struct one *)0)->n), #n)
AT(a); AT(x); AT(p); AT(pp); AT(ap); AT(m); AT(f); AT(g); AT(cp); AT(ci); AT(en); AT(ea); AT(ep); AT(u); AT(ua); AT(up); AT(bf1); AT(bf2); AT(k); AT(z); AT(end);
_Static_assert(sizeof(struct s) == sizeof(struct one), "size");

int main(void) {
    s.x[2].a = 7; s.p = &s.x[2]; s.pp = &s.p; s.ap[1] = s.p; s.m[1][2].a = 9; s.f = mk; s.g = gp;
    s.ea[3] = E2; s.ua[1].c[8] = 5; s.up = &s.ua[1]; s.z.a = 3; s.cp = &s.a;
    if ((*s.pp)->a != 7 || s.ap[1]->a != 7 || s.m[1][2].a != 9) return 1;
    if (s.f(12).a != 12 || s.g()->a != 41) return 2;
    if (s.ea[3] != 1 || s.up->c[8] != 5 || s.z.a != 3 || s.cp != &s.a) return 3;
    return 0;
}
