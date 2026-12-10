/* A complex value is true when either part is nonzero, in every condition
 * context. The ternary operator used to test the object's address, and an
 * integer part was compared as a float bit pattern. */
#include <stdio.h>

static _Complex double zd = 0.0;
static _Complex double nzd = -0.0 - 0.0i;
static _Complex double imd = 0.0 + 1.0i;
static _Complex float imf = 0.0f + 2.0fi;
static _Complex int zi = 0;
static _Complex int top = -2147483647 - 1;
static _Complex int onlyimag = 0 + 5i;
static _Complex short zs = 0;
static _Complex short ims = 0 + 7i;

#define CHECK(x) printf("%d%d%d%d%d ", ((x) ? 1 : 2), !!(x), !(x), (x) && 1, (x) || 0)

int main(void) {
    CHECK(zd); CHECK(nzd); CHECK(imd); CHECK(imf);
    printf("\n");
    CHECK(zi); CHECK(top); CHECK(onlyimag); CHECK(zs); CHECK(ims);
    printf("\n");
    int a = 0, b = 0, c = 0, n = 0;
    if (imd) a = 1;
    if (zd) b = 1;
    while (onlyimag) { c = 1; break; }
    for (; zi;) n = 1;
    printf("%d%d%d%d\n", a, b, c, n);
    int count = 0;
    int skip_and = 0 && (++count, imd);
    int skip_or = 1 || (++count, zd);
    int take_and = 1 && (++count, imd);
    int take_or = 0 || (++count, onlyimag);
    printf("%d%d%d%d %d\n", skip_and, skip_or, take_and, take_or, count);
    return 0;
}
