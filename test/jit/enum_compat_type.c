/* An enum with no negative enumerator is compatible with unsigned int, one
 * with a negative enumerator with int, and two enums stay distinct. */
#include <stdio.h>

enum A { A0, A1, A2 };
enum B { B0 };
enum S { M = -1, N };
typedef enum A AT;
struct R { enum A f : 2; enum A h; };

#define KIND(x) _Generic((x), unsigned: 1, int: 2, default: 0)
#define WHICH(x) _Generic((x), enum A: 1, enum B: 2, enum S: 3, default: 0)

__attribute__((noinline)) static int above(enum A v) { return v - 1 > 0; }
__attribute__((noinline)) static enum A from_int(int v) { return v; }

int main(void) {
    int ok = 1;
#define CHECK(e) ((e) ? 1 : (printf("line %d failed\n", __LINE__), ok = 0))
    enum A a = A0;
    AT t = A0;
    enum B b = B0;
    enum S s = N;
    struct R r = {A2, A0};
    CHECK(KIND(a) == 1 && KIND(+a) == 1 && KIND(t) == 1 && KIND(a + 1) == 1);
    CHECK(KIND(s) == 2 && KIND(s + 1) == 2 && KIND(A1) == 2 && KIND(r.f + 0) == 2);
    CHECK(WHICH(a) == 1 && WHICH(t) == 1 && WHICH(b) == 2 && WHICH(s) == 3);
    CHECK(a - 1 > 0 && !(s - 1 > 0) && above(a) && r.h - 1 > 0);
    CHECK(from_int(-1) > 0 && (double)from_int(-1) > 4.0e9);
    CHECK(r.f == 2 && !(r.f - 3 > 0));
    CHECK(__builtin_types_compatible_p(enum A, unsigned));
    CHECK(!__builtin_types_compatible_p(enum A, enum B));
    CHECK(__builtin_types_compatible_p(enum S, int));
    a--;
    CHECK(a > 0 && a >> 28 == 15);
    unsigned *q = &a;
    *q = 3;
    CHECK(a == 3);
    return !ok;
}
