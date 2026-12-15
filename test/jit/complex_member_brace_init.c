/* Sprint 579: brace-init of a _Complex float struct member stored
 * the parts at double width/stride (element size defaulted to 8
 * when the member type carried no base), corrupting both parts.
 * Array-element and global forms were already correct. */
#include <complex.h>
#include <stdio.h>

struct SF { _Complex float z; int n; };
struct SD { _Complex double z; int n; };
struct Inner { _Complex float z; };
struct Outer { int a; struct Inner in; int b; };

static struct SF g = {1.0f + 2.0f * I, 7};

int main(void) {
    struct SF s = {1.0f + 2.0f * I, 7};
    struct SF d = {.n = 9, .z = 3.0f + 4.0f * I};
    struct SD w = {5.0 + 6.0 * I, 11};
    struct Outer o = {1, {7.0f + 8.0f * I}, 2};
    _Complex float a[2] = {1.0f + 2.0f * I, 3.0f + 4.0f * I};
    struct SF arr[2] = {{1.0f + 2.0f * I, 1}, {3.0f + 4.0f * I, 2}};
    printf("g %g %g %d\n", crealf(g.z), cimagf(g.z), g.n);
    printf("s %g %g %d\n", crealf(s.z), cimagf(s.z), s.n);
    printf("d %g %g %d\n", crealf(d.z), cimagf(d.z), d.n);
    printf("w %g %g %d\n", creal(w.z), cimag(w.z), w.n);
    printf("o %d %g %g %d\n", o.a, crealf(o.in.z), cimagf(o.in.z), o.b);
    printf("a %g %g %g %g\n", crealf(a[0]), cimagf(a[0]),
           crealf(a[1]), cimagf(a[1]));
    printf("arr %g %g %d %g %g %d\n", crealf(arr[0].z), cimagf(arr[0].z),
           arr[0].n, crealf(arr[1].z), cimagf(arr[1].z), arr[1].n);
    return 0;
}
