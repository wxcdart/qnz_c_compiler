struct Ref { int *ptr; };
static int global_array[16];

static int run(int n) {
    unsigned short rows[n][2];
    unsigned char nested[n][2][2];
    static int local_array[16];
    static int *global_scalar = (global_array) + sizeof(rows[0]);
    static struct Ref global_brace = { (global_array) + 12 / sizeof(rows[1]) };
    static int *local_scalar = (local_array) + 12 / sizeof(nested[0]);
    static struct Ref local_brace = { (local_array) + sizeof(nested[1]) };
    int *automatic = (local_array) + sizeof(rows[0]);
    return global_scalar == global_array + 4 && global_brace.ptr == global_array + 3 &&
           local_scalar == local_array + 3 && local_brace.ptr == local_array + 4 &&
           automatic == local_array + 4;
}

int main(void) { return !run(2) || !run(3); }
