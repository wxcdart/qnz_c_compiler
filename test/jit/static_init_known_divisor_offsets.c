struct Ref { int *ptr; };

static int a[] = {3, 5, 7, 11, 17};
static int *p = (a) + ((16 / 2) / 2) - 1;
static struct Ref b = { &a[1] + 6 / 2 };

int main(void) {
    static int c[] = {19, 23, 29, 31, 37};
    static int *q = (c) + (sizeof(long) / sizeof(long));
    static struct Ref d = { (&c[3]) + (-7 / 2) };
    if (p != &a[3] || b.ptr != &a[4]) return 1;
    if (q != &c[1] || d.ptr != &c[0]) return 2;
    return 0;
}
