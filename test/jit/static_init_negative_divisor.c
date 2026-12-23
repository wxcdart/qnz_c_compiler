struct Ref { int *ptr; };

static int a[] = {3, 5, 7, 11, 17};
static unsigned char unit;
static int *p = (&a[4]) + 6 / -2;
static struct Ref b = { (&a[4]) + 6 / (1 - 3) };

int main(void) {
    static int *q = (&a[1]) + (8 / (1 - 3)) / (1 - 3);
    static struct Ref d = { (&a[1]) + sizeof(unit) / (-2) };
    if (p != &a[1] || b.ptr != &a[1] || q != &a[3] || d.ptr != &a[1]) return 1;
    return 0;
}
