struct Ref { int *ptr; };
struct ByteRef { unsigned char *ptr; };

static int a[] = {3, 5, 7, 11, 17};
static int *p = (2 * 1) + (&a[1]);
static struct Ref b = { (unsigned char)257 + (&(a[1])) };
static unsigned char bytes[] = {19, 23, 29, 31};
static struct ByteRef narrow = { 2 + &bytes[1] };

int main(void) {
    static int a[] = {37, 41, 43, 47, 53};
    static int *q = (-2) + (&a[3]);
    static struct Ref d = { ((2 * 1) + (&a[1])) + 1 };
    if (*p != 11 || *b.ptr != 7 || *narrow.ptr != 31) return 1;
    if (q != &a[1] || d.ptr != &a[4]) return 2;
    return 0;
}
