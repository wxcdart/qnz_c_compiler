/* Sprint 1430: _Complex _Float128 objects/values lower on x86-64
 * (two binary128 parts). Cases 1-3 and 6-11 compile; cases 4-5
 * (parameter/return definitions) are the excluded ABI placement
 * residual and must be diagnosed. Prototypes stay valid. */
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
