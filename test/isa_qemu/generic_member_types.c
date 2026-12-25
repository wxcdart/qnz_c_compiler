/* Sprint 1243: type selection on a member sees the declared type. */
#define IS(expr, type) _Static_assert(_Generic(expr, type: 1, default: 0), #expr " is " #type)

struct s {
    char c;
    signed char sc;
    unsigned char uc;
    char *pc;
    const char *pcc;
    char **ppc;
    char ac[4];
    char *apc[2];
    const char cc;
    volatile char vc;
    long double ld;
    long double *pld;
    long double ald[2];
#ifdef __x86_64__
    __float128 q;
    __float128 *pq;
#endif
    _Complex float cf;
    int (*fi)(char);
    char (*fc)(void);
    float *pf;
    void *pv;
};

struct s g, *p;

IS(g.c, char);
IS(p->c, char);
IS(((struct s *)0)->c, char);
_Static_assert(_Generic(g.c, signed char: 1, unsigned char: 2, default: 3) == 3, "plain char is distinct");
IS(g.sc, signed char);
IS(g.uc, unsigned char);
IS(g.pc, char *);
IS(g.pcc, const char *);
_Static_assert(_Generic(g.pcc, char *: 1, default: 2) == 2, "pointee const is kept");
IS(g.ppc, char **);
IS(g.ac, char *);
IS(g.ac[0], char);
IS(g.apc, char **);
IS(g.cc, char);
IS(&p->cc, const char *);
IS(g.vc, char);
IS(&p->vc, volatile char *);
IS(g.ld, long double);
IS(g.pld, long double *);
IS(g.ald, long double *);
#ifdef __x86_64__
IS(g.q, __float128);
IS(g.pq, __float128 *);
#endif
IS(g.cf, _Complex float);
IS(g.fi, int (*)(char));
IS(g.fc, char (*)(void));
IS(g.pf, float *);
IS(g.pv, void *);
_Static_assert(__builtin_types_compatible_p(__typeof__(g.c), char), "typeof member");
_Static_assert(sizeof(g.ac) == 4 && sizeof(g.cf) == 8, "member sizes unchanged");

int main(void) {
    g.cf = 3;
    __typeof__(g.cf) z = g.cf * 2;
    __typeof__(g.c) ch = 'x';
    return !(__real__ z == 6 && __imag__ z == 0 && ch == 'x');
}
