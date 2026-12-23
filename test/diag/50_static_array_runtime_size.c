struct Ref { int *ptr; };
static int a[8];

int runtime_offsets(int bound) {
    char bytes[bound];
    char rows[2][bound];
    static int *scalar = (a) + sizeof(bytes);
    static struct Ref brace = { (a) + sizeof(bytes) };
    static int *divisor = (a) + 8 / sizeof(bytes);
    static struct Ref row = { (a) + sizeof(rows[0]) };
    return scalar != brace.ptr || divisor != row.ptr;
}
