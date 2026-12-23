struct Row { int val[8]; };
struct Ref { int *ptr; };
static int a[8];
static struct Row rows[2];
static struct Ref file = { &a[2] };

static int block(void) {
    static int a[8];
    static struct Row rows[2];
    static struct Ref explicit = { &a[2] };
    static struct Ref wrapped = { ((int *)(&a[2])) };
    static struct Ref decay = { (a) + 2 };
    static struct Ref plain = { a + 2 };
    static struct Ref checked = { (&a[1]) + sizeof(int) / sizeof(int) };
    static struct Ref arrow = { &(rows->val[2]) };
    static struct Ref grouped = { &((rows + 1)->val[2]) };
    return explicit.ptr != a + 2 || wrapped.ptr != a + 2 || decay.ptr != a + 2 ||
           plain.ptr != a + 2 || checked.ptr != a + 2 || arrow.ptr != rows[0].val + 2 ||
           grouped.ptr != rows[1].val + 2;
}

int main(void) {
    return file.ptr != a + 2 || block();
}
