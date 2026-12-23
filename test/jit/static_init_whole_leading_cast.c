struct ByteRef { unsigned char *ptr; };

static int a[] = {3, 5, 7, 11, 17};
static unsigned char *p = (unsigned char *)(1 + &a[1]);
static struct ByteRef b = { (unsigned char *)(1 + &a[1] + 1) + 1 };

int main(void) {
    static unsigned char *q = ((unsigned char *)(1 + &a[1])) + 1;
    static struct ByteRef d = { (unsigned char *)(const int *)(1 + a) + 1 };
    if (p != (unsigned char *)&a[2] || b.ptr != (unsigned char *)&a[3] + 1) return 1;
    if (q != (unsigned char *)&a[2] + 1 || d.ptr != (unsigned char *)&a[1] + 1) return 2;
    return 0;
}
