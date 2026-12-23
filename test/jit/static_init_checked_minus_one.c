struct Ref { int *ptr; };
static int a[8];
static struct Ref file_brace = { (&a[4]) + 2 / -1 };
static int *file_scalar = (a) + 0 / (-1);

int main(void) {
    static int *local = (&a[4]) + 2 / (1 - 2);
    static struct Ref local_brace = { (&a[4]) + 2 / ((-1)) };
    static int *promoted = (a) + ((-2147483647LL - 1) / -1 - 2147483648LL);
    static int *unsigned_zero = (a) + 8u / (1 - 2);
    static int *leading = 0 / -1 + (a);
    return local != a + 2 || local_brace.ptr != a + 2 || file_brace.ptr != a + 2 ||
           file_scalar != a || promoted != a || unsigned_zero != a || leading != a;
}
