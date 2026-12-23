struct Ref { int *ptr; };

static int a[] = {3, 5, 7, 11, 17, 19, 23, 29};
static unsigned char widths[2];
static int *p = (a) + sizeof(widths);
static struct Ref b = { (&a[1]) + (sizeof(a[0]) / 2) };

int main(void) {
    unsigned char widths[3];
    static int *q = (a) + sizeof(widths);
    static struct Ref d = { (a) + (sizeof(widths[0]) * 2) };
    if (p != &a[2] || b.ptr != &a[3]) return 1;
    if (q != &a[3] || d.ptr != &a[2]) return 2;
    return 0;
}
