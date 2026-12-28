/* Sprint 1071: `_Atomic` may lead a struct, union or enum specifier in a
 * block-scope or member declaration (C11 6.7p1), and `_Atomic(struct S)` is a
 * member type.  An atomic aggregate member of 1, 2, 4, 8 or 16 bytes is
 * aligned to its size.  Returns the number of the first failed check. */
#define CHECK(n, e) do { if (!(e)) return (n); } while (0)

struct S { int a, b; };
struct T { char c[3]; };
union U { int i; float f; };
enum E { X, Y };

struct M {
    char c;
    _Atomic struct S s;
    struct S _Atomic t;
    _Atomic(union U) u;
    const _Atomic struct S v;
    _Atomic struct S arr[2];
    _Atomic struct S *p;
    struct S _Atomic *q;
    _Atomic(struct S) a1, a2;
    _Atomic enum E e, f;
    struct { char d; _Atomic struct S s; } in;
};
struct N { char c; _Atomic struct T t; char d; };

int main(void) {
    struct S tmp = {5, 6};
    _Atomic struct S s;
    static _Atomic struct S st;
    const _Atomic struct S cv = {3, 4};
    _Atomic union U u;
    _Atomic enum E e = Y;
    _Atomic struct Y { int q; } y;
    union U seven = {7};
    s = tmp;
    st = s;
    struct S r = st;
    u = seven;
    y.q = 9;
    CHECK(1, r.a == 5 && r.b == 6 && cv.a == 3 && e == Y && y.q == 9);
    union U back = u;
    CHECK(2, back.i == 7);

    struct M m;
    m.s = tmp;
    m.arr[1] = r;
    m.p = &s;
    m.q = &m.t;
    *m.q = r;
    m.a2 = *m.p;
    struct S o = m.a2, o2 = m.arr[1], o3 = *m.q;
    CHECK(3, o.b == 6 && o2.a == 5 && o3.b == 6);

    CHECK(4, __builtin_offsetof(struct M, s) == 8 && __builtin_offsetof(struct M, t) == 16);
    CHECK(5, __builtin_offsetof(struct M, u) == 24 && __builtin_offsetof(struct M, a1) == 72);
    CHECK(6, __builtin_offsetof(struct M, e) == 88 && __builtin_offsetof(struct M, in) == 96);
    CHECK(7, sizeof(struct M) == 112 && _Alignof(struct M) == 8);
    CHECK(8, sizeof(struct N) == 5);
    for (_Atomic struct S i = {0, 0}; i.a < 1; i.a++)
        CHECK(9, i.b == 0);
    return 0;
}
