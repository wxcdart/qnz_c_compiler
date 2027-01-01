/* Sprint 1563: a parameter or local that shares its name with a file-scope
 * object hides it, also in member access and after inlining. */
#include <stdio.h>
struct S { int type; int a[3]; struct S *next; double d; _Complex double z; };
static struct S arr[2] = {{70,{71,72,73},0,7.5,0}}, obj = {80,{81,82,83},0,8.5,0};
static struct S *ptr = &obj;
static int ints[4] = {90,91,92,93};
static int scal = 60;
static int pa(struct S *arr) { int r = arr->type + arr->a[1]; arr->type++; r += arr->type; arr->a[2] = 5; arr->type += 2; arr->type++; return r + arr->a[2] + (int)arr->d + arr[0].type + (*arr).a[0]; }
static int po(struct S *obj) { obj->type += 1; obj->d += 1; return obj->type + obj->a[0] + (int)obj->d + (int)sizeof(*obj); }
static int pv(struct S arr) { arr.type++; return arr.type + arr.a[1]; }
static int pp(struct S ptr) { ptr.type++; ptr.a[0]++; return ptr.type + ptr.a[0] + (int)sizeof(ptr); }
static int pi(int *ints) { ints[1]++; *ints += 2; return ints[0] + ints[1] + (int)sizeof(ints); }
static int ps(int scal) { int *q = &scal; scal++; return scal + *q; }
static int pc(struct S * const arr) { arr->type = 5; arr->a[0] += 1; arr->type++; return arr->type + arr->a[0]; }
static int pk(const struct S * const obj) { return obj->type + obj->a[0]; }
static int pl(void *q) { struct S *arr = q; struct S ints = *arr; ints.type += 1; return ints.type + arr->type; }
static int pn(struct S *arr) { struct S *p = arr->next; p->type = 3; arr->next->type++; return arr->next->type + p->type; }
static int pb(struct S *arr) { { struct S arr = {4,{1,2,3},0,1.5,0}; arr.type++; if (arr.type != 5) return -1; } return arr->type; }
static int pz(struct S *arr) { __real__ arr->z = 2.0; arr->d = 3.0; double _Complex v = arr->z; return (int)(__real__ v + arr->d); }
int main(void) {
    struct S o = {1,{2,3,4},0,5.5,0}, n = {0}; struct S v[2] = {{11,{12,13,14},0,1.0,0}}; int w[4] = {1,2,3,4};
    printf("%d\n", pa(&o)); printf("%d\n", po(&o)); printf("%d\n", pv(o)); printf("%d\n", pp(o)); printf("%d\n", pi(w));
    printf("%d\n", ps(3)); printf("%d\n", pc(&o)); printf("%d\n", pk(&o)); printf("%d\n", pl(&o)); o.next = &n; printf("%d\n", pn(&o)); printf("%d\n", pb(&o)); printf("%d\n", pz(v));
    printf("%d %d %d %d %d\n", arr[0].type, obj.type, ptr->type, ints[0] + ints[1], scal);
    return 0;
}
