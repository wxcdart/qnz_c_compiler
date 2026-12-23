struct Ref { int *ptr; };
struct ByteRef { unsigned char *ptr; };
static int a[6] = {3, 5, 7, 11, 17, 19};
static struct Ref p = { (&a[1]) + (2 * 1) };
static struct Ref q = { .ptr = ((&a[1])) + ((1 + 2) - 1) };
static struct ByteRef byte = { ((unsigned char *)&a[1]) + (2 * 1) };

int main(void) {
    static int b[6] = {2, 4, 6, 8, 10, 12};
    static struct Ref local = { (&b[1]) + (2 * 1) - 1 };
    static struct Ref cast = { .ptr = ((int *)&b[1]) + (2 * 1) };
    if (p.ptr != &a[3] || q.ptr != &a[3] || byte.ptr != (unsigned char *)&a[1] + 2) return 1;
    if (local.ptr != &b[2] || cast.ptr != &b[3]) return 2;
    *p.ptr = 23;
    *local.ptr = 29;
    return *q.ptr != 23 || a[3] != 23 || b[2] != 29;
}
