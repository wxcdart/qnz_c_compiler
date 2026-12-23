/* Named lvalue addresses take a checked integer offset after the object. */
static int values[5] = {3, 5, 7, 11, 17};
struct Ref { int *ptr; };
static struct Ref file_product = { &values[1] + (2 * 1) };
static struct Ref file_sum = { &values[1] + ((1 + 2) - 1) };

int main(void) {
    static int a[5] = {13, 19, 23, 29, 31};
    static struct Ref block_product = { &a[1] + (2 * 1) };
    static struct Ref block_sum = { &a[1] + ((1 + 2) - 1) };
    static int *p = (&a[1]) + (2 * 1);
    static int *q = &a[1] + ((1 + 2) - 1);
    if (file_product.ptr != &values[3] || file_sum.ptr != &values[3]) return 1;
    if (block_product.ptr != &a[3] || block_sum.ptr != &a[3]) return 2;
    if (p != &a[3] || q != &a[3]) return 3;
    *block_sum.ptr = 37;
    return *p != 37 || *q != 37 || a[3] != 37;
}
