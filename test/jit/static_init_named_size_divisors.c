struct Ref { int *ptr; };

static int a[] = {3, 5, 7, 11, 17};
static unsigned char unit;
static unsigned char chars[2];
static int *p = (a) + (sizeof(a[0]) / sizeof(a[0]));
static struct Ref b = { (a) + 6 / sizeof(chars) };

int main(void) {
    static int *q = (a) + 3 / sizeof(unit);
    static struct Ref d = { (&a[1]) + 8 / sizeof(a[0]) };
    if (p != &a[1] || b.ptr != &a[3]) return 1;
    if (q != &a[3] || d.ptr != &a[3]) return 2;
    return 0;
}
