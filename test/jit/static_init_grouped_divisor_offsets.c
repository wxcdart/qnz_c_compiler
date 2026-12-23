struct Ref { int *ptr; };

static int a[] = {3, 5, 7, 11, 17};
static int *p = (a) + (8 / (3 + 1));
static struct Ref b = { (&a[1]) + (6 / (5 - 3)) };

int main(void) {
    static int *q = (a) + (12 / ((2 + 1)));
    static struct Ref d = { (a) + ((12 / (1 + 1)) / (5 - 3)) };
    if (p != &a[2] || b.ptr != &a[4]) return 1;
    if (q != &a[4] || d.ptr != &a[3]) return 2;
    return 0;
}
