/* Sprint 1275: _Generic, sizeof and typeof see the integer promotions of a
 * bit-field operand (C11 6.3.1.1p2). */
struct s { unsigned a : 3; unsigned b : 31; unsigned c : 32; int d : 5; unsigned long e : 20;
           unsigned long f : 32; unsigned long long g : 31; _Bool h : 1; long i : 12; };

#define KIND(x) _Generic((x), int: 1, unsigned: 2, default: 3)
#define CHECK(f, k) do { \
    if (KIND(v.f + 0) != k || KIND(0 + p->f) != k || KIND(+v.f) != k || KIND(-v.f) != k || \
        KIND(~v.f) != k || KIND(v.f << 1) != k || KIND(1 ? v.f : v.f) != k) return __LINE__; \
    if (sizeof(v.f + 0) != 4 || sizeof(v.f * v.f) != 4 || sizeof(v.f | v.f) != 4) return __LINE__; \
} while (0)

int main(void) {
    struct s v = {0}, *p = &v;
    CHECK(a, 1); CHECK(b, 1); CHECK(c, 2); CHECK(d, 1); CHECK(e, 1);
    CHECK(f, 2); CHECK(g, 1); CHECK(h, 1); CHECK(i, 1);
    __typeof__(v.a + 0) t = -1;
    if (t >= 0) return 1;
    return 0;
}
