/* A complete named array decay can carry literal offsets in either form. */
static int array[5] = {3, 5, 7, 11, 17};
static struct Ref { int *ptr; } file_single = { array + 1 };
static struct Ref file_repeat = { array + 3 - 1 };

int main(void) {
    static int local[5] = {13, 19, 23, 29, 31};
    static struct Ref block_repeat = { local + 3 - 1 };
    static int *wrapped = (local) + 3 - 1;
    static unsigned char *byte = ((unsigned char *)local) + 1;
    if (file_single.ptr != &array[1] || file_repeat.ptr != &array[2]) return 1;
    if (block_repeat.ptr != &local[2] || wrapped != &local[2]) return 2;
    if (byte != (unsigned char *)local + 1) return 3;
    *block_repeat.ptr = 37;
    return *wrapped != 37 || local[2] != 37;
}
