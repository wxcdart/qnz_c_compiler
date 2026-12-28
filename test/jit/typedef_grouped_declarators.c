/* Sprint 1070: each declarator of a typedef list applies to the specifier
 * type on its own (C99 6.7.5).  Returns the number of the first failed
 * check.  struct/union/enum specifiers take other paths and are not here. */
#define CHECK(n, e) do { if (!(e)) return (n); } while (0)

static int inc(int x) { return x + 1; }

typedef int (*f1)(int), (*f2)(int);
typedef int A[3], (*pa)[3], *ip, (*fa[2])(int), ff(int), v;
typedef char (*(g1)), (name);
typedef int *(*a_t)(void), b_t;
typedef const int *(*c_t)(void), *d_t;
typedef unsigned long (*h1)(void), U[2], u1;

int main(void) {
    f1 a = inc;
    f2 b = inc;
    CHECK(1, a(1) == 2 && b(2) == 3);
    A x = {1, 2, 3};
    pa p = &x;
    ip q = x;
    CHECK(2, (*p)[2] == 3 && *q == 1 && sizeof(pa) == sizeof(void *) && sizeof(A) == 3 * sizeof(int));
    fa arr = {inc, inc};
    ff *h = inc;
    v n = 5;
    CHECK(3, arr[1](3) == 4 && h(4) == 5 && n == 5 && sizeof(fa) == 2 * sizeof(void *));
    g1 s = 0;
    name ch = 'c';
    CHECK(4, sizeof s == sizeof(void *) && sizeof ch == 1);
    CHECK(5, sizeof(b_t) == sizeof(int) && sizeof(d_t) == sizeof(void *) &&
             sizeof(a_t) == sizeof(void *) && sizeof(U) == 2 * sizeof(long) && sizeof(u1) == sizeof(long));
    {
        typedef int (*l1)(int), (*l2)(int), L;
        l1 m = inc;
        l2 o = inc;
        L l = 7;
        CHECK(6, m(1) == 2 && o(2) == 3 && l == 7 && sizeof(L) == sizeof(int));
    }
    {
        int k = 3;
        typedef int B[k], C[k + 1];
        B y;
        C z;
        CHECK(7, sizeof y == 3 * sizeof(int) && sizeof z == 4 * sizeof(int));
    }
    return 0;
}
