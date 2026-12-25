/* __auto_type drops the initializer's top-level qualifiers, and member
 * access applies to function call results in unevaluated type lookup. */
#define K(x) _Generic(&(x), int *: 1, const int *: 2, volatile int *: 3, \
                      const char **: 4, default: 9)

struct S {
    int m;
    int a[2];
    const char *cp;
    volatile int v;
};
static struct S g = {7, {8, 9}, "x", 2};

static struct S *get(void) { return &g; }
static struct S val(void) { return g; }

int main(void) {
    const int ci = 1;
    volatile int vi = 2;
    const int *pi = &ci;
    const struct S *cs = &g;

    __auto_type a = ci;
    __auto_type b = vi;
    __auto_type c = *pi;
    __auto_type d = cs->m;
    __auto_type e = cs->v;
    __auto_type f = cs->cp;
    __auto_type h = get()->m;
    __auto_type i = val().a[1];
    const __auto_type j = ci;
    volatile __auto_type k = ci;

    if (K(a) != 1 || K(b) != 1 || K(c) != 1 || K(d) != 1 || K(e) != 1) return 1;
    if (K(f) != 4 || K(h) != 1 || K(i) != 1) return 2;
    if (K(j) != 2 || K(k) != 3) return 3;
    a = b = c = d = e = 5;
    if (a + b + c + d + e != 25) return 4;
    if (h != 7 || i != 9) return 5;
    if (sizeof(get()->a) != 2 * sizeof(int) || sizeof(val().m) != sizeof(int)) return 6;
    __typeof__(get()->a[1]) t = get()->a[1];
    if (t != 9) return 7;
    return 0;
}
