struct Nested { int a[3]; };
struct Row { int pad; struct Nested n; };
struct Ref { int *p; };
static struct Row cells[2] = {{88, {{3, 5, 7}}}, {99, {{11, 13, 17}}}};
static int *file = cells->n.a + 2;
static struct Ref file_brace = { cells->n.a + 1 };
static int test_local(int n) {
    static struct Row cells[2] = {{66, {{19, 23, 29}}}, {77, {{31, 37, 41}}}};
    static int *scalar = cells->n.a + 2;
    static struct Ref brace = { cells->n.a + 1 };
    if (scalar != &cells[0].n.a[2] || brace.p != &cells[0].n.a[1]) return 0;
    *scalar += n;
    *brace.p += n;
    return cells[0].n.a[1] + cells[0].n.a[2];
}
int main(void) {
    return file != &cells[0].n.a[2] || file_brace.p != &cells[0].n.a[1] ||
           *file != 7 || *file_brace.p != 5 || test_local(2) != 56 || test_local(3) != 62;
}
