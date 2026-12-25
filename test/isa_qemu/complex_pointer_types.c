/* Sprint 1244: _Complex applies to the scalar under pointer and array layers,
 * and each member of a declaration list sizes from the specifiers. */
#include <stddef.h>

#define IS(expr, type) _Static_assert(_Generic(expr, type: 1, default: 0), #expr " is " #type)

typedef _Complex double *cdp;
typedef _Complex float *cfp;

_Complex double gv, *gp;
double _Complex *gpost;
cdp gt;
struct first { _Complex float *m; _Complex double *d[2]; } f;
struct later { _Complex float x, *m; _Complex double y, *d; } l;
union u { _Complex float *p, x; };

/* A non-pointer after a pointer keeps its own size. */
struct after_int { int *p, i; char t; };
struct after_char { char *q, c; char t; };
struct after_complex { _Complex float *p, x; char t; };
struct after_array { char *p, b[4]; char t; };
struct ref_int { int *p; int i; char t; };
struct ref_char { char *q; char c; char t; };
struct ref_complex { _Complex float *p; _Complex float x; char t; };
struct ref_array { char *p; char b[4]; char t; };
#define SAME(a, b, member) \
    _Static_assert(sizeof(struct a) == sizeof(struct b) && \
                   offsetof(struct a, member) == offsetof(struct b, member) && \
                   sizeof(((struct a *)0)->member) == sizeof(((struct b *)0)->member), #a)
SAME(after_int, ref_int, i);
SAME(after_char, ref_char, c);
SAME(after_complex, ref_complex, x);
SAME(after_array, ref_array, b);
_Static_assert(sizeof(union u) >= sizeof(_Complex float), "union member size");

IS(gp, _Complex double *);
IS(gpost, _Complex double *);
IS(gt, _Complex double *);
IS(f.m, _Complex float *);
IS(f.d[0], _Complex double *);
IS(l.m, _Complex float *);
IS(l.d, _Complex double *);
IS((_Complex float *)0, _Complex float *);
IS((const _Complex float *)0, const _Complex float *);
_Static_assert(sizeof *gt == sizeof(_Complex double), "typedef pointee");
_Static_assert(sizeof *f.m == sizeof(_Complex float), "first member pointee");
_Static_assert(sizeof *l.m == sizeof(_Complex float), "later member pointee");
_Static_assert(sizeof(_Complex float *) == sizeof(void *), "pointer, not complex");
_Static_assert(sizeof(_Complex float[3]) == 3 * sizeof(_Complex float), "array of complex");
_Static_assert(sizeof(_Complex long double *) == sizeof(void *), "long double pointer");

static float im_f(_Complex float *p) { return __imag__ p[1]; }

int main(void) {
    _Complex float v[2] = {1 + 2i, 3 + 4i};
    _Complex double w[2] = {5 + 6i, 7 + 8i};
    f.m = v;
    f.d[1] = w;
    l.m = v;
    l.d = w;
    gt = w;
    cfp cp = v;
    void *vp = v;
    if (__imag__ *f.m != 2 || __imag__ f.m[1] != 4 || __imag__ f.d[1][1] != 8) return 1;
    if (__imag__ *l.m != 2 || __imag__ l.m[1] != 4 || __imag__ l.d[1] != 8) return 2;
    if (__imag__ gt[1] != 8 || __imag__ cp[1] != 4) return 3;
    if (__imag__ ((_Complex float *)vp)[1] != 4 || im_f(v) != 4) return 4;
    return 0;
}
