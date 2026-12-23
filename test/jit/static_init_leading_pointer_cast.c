struct ByteRef { unsigned char *ptr; };

static int a[] = {3, 5, 7, 11, 17};
static int *p = 2 + (int *)(const int *)&a[1];
static struct ByteRef b = { 1 + (unsigned char *)(int *)&a[1] };

int main(void) {
    static int *q = ((2 + (int *)(&a[1]))) + 1;
    static struct ByteRef d = { (1 + ((unsigned char *)&a[1])) + 1 };
    if (p != &a[3] || b.ptr != (unsigned char *)&a[1] + 1) return 1;
    if (q != &a[4] || d.ptr != (unsigned char *)&a[1] + 2) return 2;
    return 0;
}
