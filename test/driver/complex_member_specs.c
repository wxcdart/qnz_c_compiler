/* Member spellings of complex types: bare `_Complex`, `_Atomic` between the
 * base and `_Complex`, and `_Atomic(T _Complex)`. */
#include <stddef.h>

typedef _Complex C;
typedef _Complex float F;

struct bare { char c; _Complex *p; _Complex a[2]; C t; char d; _Complex x, y; };
struct split { char c; double _Atomic _Complex z; char d; _Complex float _Atomic f; };
struct paren { char c; _Atomic(double _Complex) z; char d; _Atomic(float _Complex) f; };
struct alias { char c; _Atomic C u; char d; C _Atomic v; char e; _Atomic(F) f; };
struct wide { char c; long double _Complex z; char d; };

int main(void) {
    _Complex v = 4.0 + 5.0i;
    if (sizeof(C) != 16 || offsetof(struct bare, p) != 8 || sizeof(struct bare) != 104) return 1;
    if (offsetof(struct split, z) != 16 || offsetof(struct split, f) != 40 || sizeof(struct split) != 48) return 2;
    if (offsetof(struct paren, z) != 16 || offsetof(struct paren, f) != 40 || sizeof(struct paren) != 48) return 3;
    if (offsetof(struct alias, u) != 16 || offsetof(struct alias, v) != 48 ||
        offsetof(struct alias, f) != 72 || sizeof(struct alias) != 80) return 4;
    if (sizeof(struct wide) != 2 * _Alignof(long double) + 2 * sizeof(long double) ||
        offsetof(struct wide, z) != _Alignof(long double)) return 5;

    struct bare b;
    b.p = &v;
    b.a[1] = v;
    b.t = v;
    b.x = v;
    b.y = v * 2;
    if (__real__ *b.p != 4 || __imag__ b.a[1] != 5 || __imag__ b.t != 5 ||
        __imag__ b.x != 5 || __real__ b.y != 8) return 6;

    struct paren q;
    q.z = v;
    q.f = 1.0f + 2.0if;
    if (__imag__ q.z != 5 || __imag__ q.f != 2) return 7;
    return 0;
}
