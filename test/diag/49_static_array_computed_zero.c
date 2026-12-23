struct Ref { int *ptr; };
static int a[5];
static int *file_scalar = (a) + (4 / (2 - 2));
static struct Ref file_brace = { a + 4 / ((3 - 3)) };

int main(void) {
    static int *local_scalar = (a) + (4 / (0 + 0));
    static struct Ref local_brace = { (a) + (4 / (1 - 1)) };
    return file_scalar == file_brace.ptr || local_scalar == local_brace.ptr;
}
