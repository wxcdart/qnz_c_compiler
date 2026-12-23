struct Ref { int *ptr; };
struct ByteRef { unsigned char *ptr; };
static int a[8] = {3, 5, 7, 11, 17, 19, 23, 29};
static int *p = (a) + (unsigned char)257;
static struct Ref q = { (&a[1]) + (_Bool)(2 * 3) };
static struct ByteRef bytes = { ((unsigned char *)&a[1]) + ((int)2 * 1) };

int main(void) {
    static int b[8] = {2, 4, 6, 8, 10, 12, 14, 16};
    static int *local = b + ((long)(short)2 + 1);
    static struct Ref alias = { .ptr = (&b[1]) + ((int)2 * 1) - 1 };
    if (p != &a[1] || q.ptr != &a[2]) return 1;
    if (bytes.ptr != (unsigned char *)a + sizeof(int) + 2) return 2;
    if (local != &b[3] || alias.ptr != &b[2]) return 3;
    *p = 31;
    *alias.ptr = 37;
    return a[1] != 31 || b[2] != 37;
}
