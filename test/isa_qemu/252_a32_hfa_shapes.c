/* Homogeneous float aggregates (record arrays, unions, packed) and small
 * vector alignment (Sprint 1494). */
#include <stdio.h>

typedef float __attribute__((vector_size(8))) V2f;
typedef struct { struct { double x, y; } p[2]; } NestD;
typedef struct __attribute__((packed)) { float a, b; } PackF;
typedef struct { char c; PackF p; } Odd;
typedef struct { union { float a[3]; struct { float x, y, z; } s; } u; } UnionF3;
typedef struct { V2f a; float b; } Vec3f;

static NestD nd(NestD v, double z) { v.p[1].y += z; return v; }
static PackF pf(PackF v) { PackF r = {v.b, v.a}; return r; }
static UnionF3 uf(UnionF3 v, float z) { v.u.s.z += z; return v; }
static float vf(Vec3f v, float z) { return v.a[1] * 10 + v.b + z; }

int main(void) {
    NestD (*volatile f1)(NestD, double) = nd;
    PackF (*volatile f2)(PackF) = pf;
    UnionF3 (*volatile f3)(UnionF3, float) = uf;
    float (*volatile f4)(Vec3f, float) = vf;
    NestD n = {{{1, 2}, {3, 4}}};
    Odd o = {0, {5, 6}};
    UnionF3 u = {{{7, 8, 9}}};
    Vec3f v = {{1, 2}, 3};
    n = f1(n, 10);
    o.p = f2(o.p);
    u = f3(u, 100);
    printf("%d %d %d %d\n", (int)n.p[0].x, (int)n.p[1].y, (int)o.p.a, (int)o.p.b);
    printf("%d %d %d\n", (int)u.u.a[0], (int)u.u.a[2], (int)f4(v, 4));
    printf("%d %d %d %d\n", (int)sizeof(Vec3f), (int)_Alignof(Vec3f), (int)sizeof(V2f),
           (int)_Alignof(V2f));
    return 0;
}
