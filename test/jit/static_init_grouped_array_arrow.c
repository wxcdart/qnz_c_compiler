struct Inner { int a[3]; };
struct Row { int pad; struct Inner nested; };
struct Ref { int *p; };
static struct Row cells[2] = {{99, {{3, 5, 7}}}, {100, {{11, 13, 17}}}};
static int *file = &((cells + 1)->nested.a[2]);
static int *file_offset = &(cells + 1)->nested.a[2] - 1;
static struct Ref brace = { &((cells + (1))->nested.a[1]) };
static struct Ref brace_offset = { (&((cells + 2 - 1)->nested.a[2])) - 1 };
static int check_local(int increment) {
    static struct Row locals[2] = {{98, {{19, 23, 29}}}, {101, {{31, 37, 41}}}};
    static int *scalar = &((locals + 1)->nested.a[2]);
    static struct Ref local_brace = { &(locals + 1)->nested.a[1] };
    if (scalar != &locals[1].nested.a[2] || local_brace.p != &locals[1].nested.a[1]) return 0;
    *scalar += increment;
    *local_brace.p += increment;
    return locals[1].nested.a[0] + locals[1].nested.a[1] + locals[1].nested.a[2];
}
int main(void) {
    return file != &cells[1].nested.a[2] || *file != 17 ||
           file_offset != &cells[1].nested.a[1] || *file_offset != 13 ||
           brace.p != file_offset || brace_offset.p != file_offset ||
           check_local(2) != 113 || check_local(3) != 119;
}
