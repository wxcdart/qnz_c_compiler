/* Sprint 978: a const bitfield must not poison assignments to sibling
 * bitfields sharing its allocation unit (offset-only member match), and
 * const members initialize normally. Assigning the const member itself
 * stays an error (diag corpus). */
#include <stdio.h>

struct S { const unsigned a:4; unsigned b:4; };
struct T { const int a; int b; };
struct U { const unsigned a:4; const unsigned b:4; };

int main(void) {
    struct S s = {.a = 7, .b = 1};
    s.b = 9;
    struct S p = {7, 1};
    p.b = 8;
    struct T t = {.a = 7, .b = 1};
    t.b = 9;
    struct U u = {.b = 2, .a = 3};
    printf("%u %u %u %u %d %d %u %u\n", s.a, s.b, p.a, p.b,
           t.a, t.b, u.a, u.b);
    return !(s.a == 7 && s.b == 9 && p.a == 7 && p.b == 8 &&
             t.a == 7 && t.b == 9 && u.a == 3 && u.b == 2);
}
