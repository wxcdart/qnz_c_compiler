struct Ref { int *ptr; };
enum { STEP = 2, NEGATIVE_STEP = -2 };
static int a[8];
static struct Ref file_product = { (a) + 8 / (2 * 2) };
static struct Ref file_enum = { (a) + 6 / STEP };

int main(void) {
    static int *cast = (a) + 6 / ((unsigned char)258);
    static int *negative = (&a[4]) + 6 / NEGATIVE_STEP;
    static struct Ref local_product = { (a) + 8 / (STEP * STEP) };
    static int *zero = 1 / (2 * STEP) + (a);
    int *automatic = (a) + 8 / (2 * STEP);
    return file_product.ptr != a + 2 || file_enum.ptr != a + 3 || cast != a + 3 ||
           negative != a + 1 || local_product.ptr != a + 2 || zero != a || automatic != a + 2;
}
