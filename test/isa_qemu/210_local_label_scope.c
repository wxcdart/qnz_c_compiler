/* GNU `__label__` names are local to their block, at every -O level. */
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { printf("line %d failed\n", __LINE__); return 1; } } while (0)
#define FIRST(x) ({ __label__ done; int r = -1; if (x) { r = (x); goto done; } done: r; })
#define COUNT(n) ({ __label__ again, done; int i = 0; static const void *to[] = { &&again, &&done }; \
    again: if (++i < (n)) goto *to[0]; goto *to[1]; done: i; })

static int both(int x) { return FIRST(x) * 100 + FIRST(0); }

int main(void) {
    volatile int five = 5;
    CHECK(both(five) == 499);
    CHECK(FIRST(five) == 5 && FIRST(five - 5) == -1);
    CHECK(FIRST(FIRST(five)) == 5);
    CHECK(COUNT(3) == 3);
    CHECK(COUNT(five) == 5);

    int c = 0, d = 0;
    { __label__ done; if (five) { c = 5; goto done; } c = -1; done: ; }
    { __label__ done; if (!five) { d = 1; goto done; } d = -1; done: ; }
    CHECK(c == 5 && d == -1);
    return 0;
}
