struct Ref { int *ptr; };
static int a[4];
static int *file_scalar = (a) + (-9223372036854775807LL - 1LL) / -1;
static struct Ref file_brace = { (&a[0]) + (-2147483647 - 1) / (-1) };

int check(void) {
    static int *local_scalar = (&a[0]) + (-2147483647 - 1) / (1 - 2);
    static struct Ref local_brace = { (a) + (-9223372036854775807LL - 1LL) / (-1) };
    return file_scalar == file_brace.ptr || local_scalar == local_brace.ptr;
}
