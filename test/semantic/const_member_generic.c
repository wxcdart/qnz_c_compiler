/* Sprint 1247: members keep their own and their object's const and volatile in
 * type selection, const _Complex type names keep const, and arrays of atomic
 * complex members keep the part alignment, as GCC does. */
struct in { int a; };
struct s { const struct in c; volatile struct in v; struct in pl; int a[2]; int m[2][2]; int k; int *p; const _Complex double z; _Complex float w; };
static struct s x;
static const struct s cx;
static const struct s *cp = &x;
static volatile struct s vx;
static const _Complex double g;
#define IS(e, T) _Static_assert(_Generic(e, T: 1, default: 0), #e " is " #T)
struct al { char c; _Atomic _Complex float one; char d; _Atomic _Complex float arr[2]; char e; _Atomic _Complex float m[2][2]; } al;
struct al2 { char c; _Atomic _Complex double x[2], y, z[1]; char t; _Atomic _Complex short v[3]; };
_Static_assert(__builtin_offsetof(struct al, one) == 8, "lone member keeps object alignment");
_Static_assert(__builtin_offsetof(struct al, arr) == 20, "array member");
_Static_assert(__builtin_offsetof(struct al, m) == 40 && sizeof(struct al) == 72, "nested array member");

int main(void) {
    IS(&x.c, const struct in *);
    IS(&x.v, volatile struct in *);
    IS(&x.pl, struct in *);
    IS(&cx.pl, const struct in *);
    IS(&cp->pl, const struct in *);
    IS(&cp->pl.a, const int *);
    IS(&cx.k, const int *);
    IS(&vx.k, volatile int *);
    IS(cx.a, const int *);
    IS(&cp->m[1][1], const int *);
    IS(&cx.p, int *const *);
    IS(&x.z, const _Complex double *);
    IS(&cx.w, const _Complex float *);
    IS(&x.w, _Complex float *);
    IS(&g, const _Complex double *);
    IS(&g, const double _Complex *);
#if defined(__x86_64__) /* GCC's layout leaves the parts 4-aligned: 32-bit atomics fault */
    al.arr[1] = 3 + 4i;
    al.one = al.arr[1];
    al.m[1][1] = al.one;
    if (__real__ al.m[1][1] != 3 || __imag__ al.m[1][1] != 4) return 1;
#endif
    return 0;
}
