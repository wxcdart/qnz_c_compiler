struct Ref { int *ptr; };

static int a[] = {3, 5, 7, 11, 17};
static int *p = (2 * 1) + (a);
static struct Ref b = { sizeof(char) + (a) };

int main(void) {
    static int a[] = {19, 23, 29, 31, 37};
    static int *q = (unsigned char)257 + (a);
    static struct Ref d = { ((2 * 1) + (a)) + 1 };
    if (*p != 7 || *b.ptr != 5) return 1;
    if (q != &a[1] || d.ptr != &a[3]) return 2;
    return 0;
}
