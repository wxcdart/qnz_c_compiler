#include <stdio.h>
/* 16-byte vector returned from a function: both 8-byte halves must reach
 * the return registers (the low half was clobbered by the high-half address
 * arithmetic on AArch64). */
typedef int v4si __attribute__((vector_size(16)));
typedef long long v2di __attribute__((vector_size(16)));
#ifdef __ZEROCC__
/* the builtin path used by the NEON/SVE headers returns the vector through a
 * 16-byte stack object */
v4si load4(const int *p) { v4si z; return __builtin_zerocc_vload128(z, p); }
v2di load2(const long long *p) { v2di z; return __builtin_zerocc_vload128(z, p); }
#else
v4si load4(const int *p) { v4si v; __builtin_memcpy(&v, p, 16); return v; }
v2di load2(const long long *p) { v2di v; __builtin_memcpy(&v, p, 16); return v; }
#endif
v4si addv(v4si a, v4si b) { return a + b; }
int main(void) {
    int a[4] = {1, 2, 3, 4}, b[4] = {10, 20, 30, 40};
    long long q[2] = {0x1122334455667788LL, 0x0102030405060708LL};
    v4si x = load4(a), y = addv(x, load4(b));
    v2di z = load2(q);
    printf("%d %d %d %d\n", y[0], y[1], y[2], y[3]);
    printf("%llx %llx\n", (unsigned long long)z[0], (unsigned long long)z[1]);
    return 0;
}
