struct Nested { int a[3]; };
struct Row { int pad; struct Nested n; };
struct Ref { int *p; };
enum { step = 1 };
static struct Row cells[2] = {{101, {{3, 5, 7}}}, {102, {{11, 13, 17}}}};
static int *file = &((step + cells)->n.a[2]);
static struct Ref file_brace = { ((1 * step + cells)->n.a) + 1 };
static int *file_decay = (1 + cells)->n.a + 2;
static struct Ref file_addr = { &(step + cells)->n.a[1] };
static int check_local(int n) {
    static struct Row rows[2] = {{103, {{19, 23, 29}}}, {104, {{31, 37, 41}}}};
    static int *scalar = ((step + rows)->n.a + 2);
    static int *address = &((1 + rows)->n.a[2]);
    static struct Ref brace = { &((step * 1 + rows)->n.a[1]) };
    static struct Ref decay = { (1 + rows)->n.a + 1 };
    if (scalar != &rows[1].n.a[2] || address != scalar || brace.p != &rows[1].n.a[1] || decay.p != brace.p) return 0;
    *scalar += n;
    *brace.p += n;
    return rows[1].n.a[1] + rows[1].n.a[2];
}
int main(void) {
    return file != &cells[1].n.a[2] || file_decay != file || file_brace.p != &cells[1].n.a[1] ||
           file_addr.p != file_brace.p || *file != 17 || *file_brace.p != 13 ||
           check_local(2) != 82 || check_local(3) != 88;
}
