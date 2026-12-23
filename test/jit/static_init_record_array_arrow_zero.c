struct Nested { int a[3]; };
struct Row { int pad; struct Nested n; };
struct Ptr { int *p; };
static struct Row cells[2] = {{100, {{11, 13, 17}}}, {200, {{19, 23, 29}}}};
static int *file_direct = &cells->n.a[2];
static int *file_grouped = &((cells)->n.a[2]);
static struct Ptr file_brace = { &(cells->n.a[1]) };
static int check_local(int n) {
    static struct Row rows[2] = {{300, {{31, 37, 41}}}, {400, {{43, 47, 53}}}};
    static int *direct = &rows->n.a[2];
    static int *grouped = &((rows)->n.a[2]) - 1;
    static struct Ptr brace = { &rows->n.a[0] };
    if (direct != &rows[0].n.a[2] || grouped != &rows[0].n.a[1] || brace.p != &rows[0].n.a[0]) return 0;
    *direct += n;
    *grouped += n;
    *brace.p += n;
    return rows[0].n.a[0] + rows[0].n.a[1] + rows[0].n.a[2];
}
int main(void) {
    return file_direct != &cells[0].n.a[2] || file_grouped != file_direct ||
           file_brace.p != &cells[0].n.a[1] || *file_direct != 17 || *file_brace.p != 13 ||
           check_local(2) != 115 || check_local(3) != 124;
}
