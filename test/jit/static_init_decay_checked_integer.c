/* Array decay scales checked offsets by the type at that operation. */
enum { step = 2 };
static int values[5] = {3, 5, 7, 11, 17};
struct Ref { int *ptr; };
static struct Ref product = { values + (2 * 1) };
static struct Ref enumeration = { (values) + step };

int main(void) {
    static int a[5] = {13, 19, 23, 29, 31};
    static struct Ref brace = { a + ((1 + 2) - 1) };
    static int *p = a + step;
    static int *q = (a) + (2 * 1);
    static unsigned char *byte = ((unsigned char *)a) + (step * 1);
    if (product.ptr != &values[2] || enumeration.ptr != &values[2]) return 1;
    if (brace.ptr != &a[2] || p != &a[2] || q != &a[2]) return 2;
    if (byte != (unsigned char *)a + step) return 3;
    *brace.ptr = 37;
    return *p != 37 || *q != 37 || a[2] != 37;
}
