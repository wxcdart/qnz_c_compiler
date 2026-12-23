struct Ref { int *ptr; };
enum { ZERO_STEP = 0 };
static int a[8];
static struct Ref product = { (a) + 6 / (2 * 0) };
static int *cast = (&a[1]) + 6 / ((unsigned char)256);

int check(void) {
    static int *symbol = (a) + 6 / ZERO_STEP;
    static struct Ref leading = { 6 / (2 * ZERO_STEP) + (a) };
    return product.ptr == cast || symbol == leading.ptr;
}
