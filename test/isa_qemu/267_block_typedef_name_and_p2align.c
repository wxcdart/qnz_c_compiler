/* Sprint 1575: a block-scope function pointer typedef whose return type is a
 * typedef name hid that name, so later uses of it failed to parse. Also covers
 * inline `.p2align` up to 6. Both blocked the zstd build. */
#include <stddef.h>
#include <stdio.h>
typedef int I;
typedef enum { R0, R1 } R;
static size_t twice(size_t a) { return a * 2; }
static I neg(I a, R *r) { *r = R1; return -a; }
int main(void) {
    typedef size_t (*sf)(size_t);
    typedef const I (*nf)(I, R *);
    typedef I plain(I, R *);
    sf f = twice; nf g = neg; plain *h = neg;
    size_t n = 21; I x = 5; R r = R0;
    {
        typedef size_t (*sf2)(size_t);
        sf2 k = f;
        n = k(n);
    }
    int a = g(x, &r), b = h(x + 1, &r);
#if defined(__x86_64__)
    __asm__("nop\n.p2align 6");
    __asm__(".p2align 3");
    __asm__("nop\n.p2align 4");
#endif
    printf("%zu %d %d %d %zu\n", n, a, b, (int)r, f(sizeof(I)));
    return 0;
}
