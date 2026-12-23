struct Ref { int *ptr; };
static int a[5];
static int *file_scalar = (a) + (4 / 0);
static struct Ref file_brace = { a + 4 / (0) };

int main(void) {
    static int *local_scalar = (a) + (4 / +0);
    static struct Ref local_brace = { (a) + (4 / (-0)) };
    return file_scalar == file_brace.ptr || local_scalar == local_brace.ptr;
}
