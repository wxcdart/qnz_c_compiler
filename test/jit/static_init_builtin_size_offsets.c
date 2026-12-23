struct Ref { int *ptr; };
struct ByteRef { unsigned char *ptr; };
static int a[8] = {3, 5, 7, 11, 17, 19, 23, 29};
static int *p = (a) + (sizeof(char) + sizeof(char));
static struct Ref q = { (&a[1]) + (sizeof(char) * 2) };
static struct ByteRef bytes = { ((unsigned char *)&a[1]) + sizeof(long) };

int main(void) {
    static int b[8] = {2, 4, 6, 8, 10, 12, 14, 16};
    static int *local = b + sizeof(_Bool);
    static struct Ref alias = { .ptr = &b[1] + (sizeof(char) * sizeof(char)) };
    if (p != &a[2] || q.ptr != &a[3]) return 1;
    if (bytes.ptr != (unsigned char *)a + sizeof(int) + sizeof(long)) return 2;
    if (local != &b[1] || alias.ptr != &b[2]) return 3;
    *p = 31;
    *alias.ptr = 37;
    return a[2] != 31 || b[2] != 37;
}
