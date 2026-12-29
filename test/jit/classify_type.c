/* __builtin_classify_type gives gcc's classes, at run time and in constants. */
#include <stdio.h>

struct S { int a; } s;
union U { int a; } u;
enum E { X } e;
char c;
signed char sc;
_Bool b;
float f;
long l;
_Complex double z;
int a[3];
char *p;
int fn(void) { return 0; }

#define CLASS(x) __builtin_classify_type(x)
#define CHECK(x, want) do { if (CLASS(x) != (want)) { printf("line %d: %d\n", __LINE__, CLASS(x)); return 1; } } while (0)

static int file_char = CLASS(c);
static int file_array = CLASS(a);
_Static_assert(CLASS(c) == 1 && CLASS(a) == 5, "constant");

int main(void) {
    static int local_record = CLASS(s);
    enum { K = CLASS(f) };
    CHECK(c, 1); CHECK(sc, 1); CHECK(b, 1); CHECK(e, 1); CHECK(l, 1); CHECK('a', 1);
    CHECK((enum E)0, 1);
    CHECK(a, 5); CHECK(p, 5); CHECK("x", 5); CHECK(fn, 5); CHECK(&s, 5);
    CHECK(f, 8); CHECK(1.5L, 8); CHECK(z, 9);
    CHECK(s, 12); CHECK(u, 13);
    if (file_char != 1 || file_array != 5 || local_record != 12 || K != 8) {
        printf("constants: %d %d %d %d\n", file_char, file_array, local_record, (int)K);
        return 1;
    }
    return 0;
}
