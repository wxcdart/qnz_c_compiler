struct Ref { int *ptr; };

static int a[] = {3, 5, 7, 11, 13, 17, 19, 23};
static unsigned char unit;
static unsigned char chars[2];
static int *p = (a) + sizeof(unit++);
static struct Ref b = { (a) + 6 / sizeof(chars[0]++) };

int main(void) {
    static int *q = (&a[1]) + sizeof(a[0]--);
    static struct Ref d = { (&a[1]) + 8 / sizeof(a[0]--) };
    if (p != &a[1] || b.ptr != &a[6] || q != &a[5] || d.ptr != &a[3]) return 1;
    return unit != 0 || chars[0] != 0 || a[0] != 3;
}
