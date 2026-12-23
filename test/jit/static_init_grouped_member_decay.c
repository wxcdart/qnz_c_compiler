struct Nested { int a[3]; };
struct Row { int pad; struct Nested n; };
struct Ref { int *p; };
static struct Row cells[2] = {{100, {{11, 13, 17}}}, {200, {{19, 23, 29}}}};
static int *file = (cells + 1)->n.a + 2;
static int *inner = (((cells + 1))->n.a + 1);
static unsigned char *cast = (unsigned char *)((cells + 1)->n.a + 1) + 1;
static struct Ref file_brace = { ((cells + 1)->n.a) + 1 };
static struct Ref zero_brace = { (cells)->n.a + 1 };
static int check_local(int n) {
    static struct Row rows[2] = {{300, {{31, 37, 41}}}, {400, {{43, 47, 53}}}};
    static int *scalar = ((rows + 1)->n.a + 2) - 1;
    static struct Ref brace = { ((rows + 1))->n.a + 2 };
    if (scalar != &rows[1].n.a[1] || brace.p != &rows[1].n.a[2]) return 0;
    *scalar += n;
    *brace.p += n;
    return rows[1].n.a[1] + rows[1].n.a[2];
}
int main(void) {
    return file != &cells[1].n.a[2] || inner != &cells[1].n.a[1] || file_brace.p != inner ||
           cast != (unsigned char *)&cells[1].n.a[1] + 1 ||
           zero_brace.p != &cells[0].n.a[1] || *file != 29 || *inner != 23 ||
           check_local(2) != 104 || check_local(3) != 110;
}
