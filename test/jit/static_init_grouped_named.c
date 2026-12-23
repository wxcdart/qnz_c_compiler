struct Cell { int pad; int a[3]; };
struct Outer { struct Cell cells[2]; };
struct Ref { int *p; };
static struct Outer g = { {{ 97, { 3, 5, 7 } }, { 99, { 11, 13, 17 } }} };
static int *file = &(g.cells[1].a[2]);
static int *post = &((g).cells[0].a)[1];
static int *offset = &(g.cells[1].a[2]) - 1;
static struct Ref brace = { &(g.cells[1].a[2]) };
static int check_local(int delta) {
    static struct Cell slot = { 23, { 19, 29, 31 } };
    static int *p = &(slot.a[1]);
    static int *q = &((slot).a)[2];
    static int *pg = &(g.cells[0].a[0]);
    if (p != &slot.a[1] || q != &slot.a[2] || *pg != 3) return 0;
    *p += delta;
    *q += delta;
    return slot.a[0] + slot.a[1] + slot.a[2];
}
int main(void) {
    return file != &g.cells[1].a[2] || brace.p != file || *file != 17 ||
           post != &g.cells[0].a[1] || *post != 5 ||
           offset != &g.cells[1].a[1] || *offset != 13 ||
           check_local(2) != 83 || check_local(3) != 89;
}
