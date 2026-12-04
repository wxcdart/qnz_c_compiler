/* Unary minus / plus on GNU float vectors: lanes were double-converted
 * (extra cvtss2sd before, cvtsd2ss after) and came out as 0. */
#include <stdio.h>
typedef float v4f __attribute__((vector_size(16)));
typedef double v2d __attribute__((vector_size(16)));
typedef int v4i __attribute__((vector_size(16)));
static v4f neg4(v4f a) { return -a; }
int main(void) {
    int bad = 0;
    v4f a = {1.5f, -2.f, 3.f, 40.f};
    v4f n = -a, p = +a, nn = neg4(neg4(a));
    float *fn = (float *)&n, *fp = (float *)&p, *fnn = (float *)&nn, *fa = (float *)&a;
    for (int i = 0; i < 4; i++) {
        if (fn[i] != -fa[i]) { printf("neg lane %d: %g\n", i, fn[i]); bad++; }
        if (fp[i] != fa[i]) { printf("pos lane %d: %g\n", i, fp[i]); bad++; }
        if (fnn[i] != fa[i]) { printf("negneg lane %d: %g\n", i, fnn[i]); bad++; }
    }
    v2d d = {2.5, -4.0}; v2d dn = -d; double *pd = (double *)&dn;
    if (pd[0] != -2.5 || pd[1] != 4.0) { printf("v2d neg\n"); bad++; }
    v4i b = {1, -2, 3, 40}; v4i bn = -b; int *pb = (int *)&bn;
    if (pb[0] != -1 || pb[1] != 2 || pb[2] != -3 || pb[3] != -40) { printf("v4i neg\n"); bad++; }
    printf(bad ? "FAIL\n" : "OK\n");
    return bad != 0;
}
