/* Sprint 1263: x86-64 has no _Complex _Float128 lowering. Declarations that
 * need no storage or value still compile; each CASE must be rejected. */
typedef _Float128 _Complex cq;
cq proto(cq, cq *);
cq *pass(cq *p) { return p; }
struct keep { cq *p; _Float128 _Complex *q; };
_Static_assert(sizeof(cq) == 32, "two binary128 parts");
#if CASE == 1
void f(void) { _Complex _Float128 v; }
#elif CASE == 2
_Float128 _Complex g;
#elif CASE == 3
static _Complex __float128 g[2];
#elif CASE == 4
void f(cq v) {}
#elif CASE == 5
cq f(void) { return 0; }
#elif CASE == 6
struct s { _Float128 _Complex z; };
#elif CASE == 7
struct s { cq z[2]; };
#elif CASE == 8
void f(cq *p) { *p = 0; }
#elif CASE == 9
double f(_Float128 _Complex *p) { return __real__ *p; }
#elif CASE == 10
void f(struct keep *s) { *s->p = 0; }
#elif CASE == 11
_Float64x _Complex g;
#endif
int main(void) {
    struct keep k = {0, 0};
    return sizeof k.p[0] != 32 || (char *)(k.p + 1) - (char *)k.p != 32;
}
