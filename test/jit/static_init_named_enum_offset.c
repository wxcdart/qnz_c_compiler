/* Enum offsets must be read as integers, without loading a C object. */
enum { step = 1 };
static int array[5] = {3, 5, 7, 11, 17};
static struct Ref { int *p; } field = { &array[1] + step };

int main(void) {
    static int local[4] = {13, 19, 23, 29};
    static int *global_elem = &array[3] - step;
    static int *local_elem = &(local[0]) + (step * 2);
    static int *wrapped_elem = (int *)((&array[1]) + step);
    if (global_elem != &array[2] || field.p != &array[2]) return 1;
    if (local_elem != &local[2] || wrapped_elem != &array[2]) return 2;
    *field.p = 31;
    *local_elem = 37;
    return *global_elem != 31 || *wrapped_elem != 31 || local[2] != 37;
}
