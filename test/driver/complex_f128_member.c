/* Sprint 1265: a member spelled `_Complex _Float128` is two binary128 parts on
 * AArch64 and RISC-V, as with a typedef. Compile only. */
struct b { _Complex _Float128 y; char d; };
struct e { _Float128 _Complex y[2]; char d; };
struct f { __complex__ __float128 y, w; char d; };
union u { _Float128 _Complex y; char d; };
struct g { char c; const _Complex __float128 y; };
struct h { _Complex _Float128 *p; _Complex _Float128 a[2][2]; };
struct j { struct { _Float128 _Complex z; } in; char d; };
_Static_assert(sizeof(struct b) == 48, "b");
_Static_assert(sizeof(struct e) == 80, "e");
_Static_assert(sizeof(struct f) == 80, "f");
_Static_assert(sizeof(union u) == 32, "u");
_Static_assert(sizeof(struct g) == 48 && _Alignof(struct g) == 16, "g");
_Static_assert(__builtin_offsetof(struct g, y) == 16, "g.y");
_Static_assert(sizeof(struct h) == 144, "h");
_Static_assert(sizeof *((struct h *)0)->p == 32, "h.p");
_Static_assert(sizeof(struct j) == 48, "j");
void copy(struct f *a, struct f *x) { a->y = x->w; *a = *x; }
