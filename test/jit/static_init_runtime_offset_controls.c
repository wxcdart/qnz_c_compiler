struct Ref { int *ptr; };
enum { STEP = 2 };
static int a[8];
static struct Ref file = { (&a[1]) + 6 / STEP };

static int check(int n) {
    int STEP = n;
    static int *fixed = (a) + 2 * sizeof(STEP) / sizeof(int);
    static struct Ref leading = { (2 * sizeof(STEP) / sizeof(int)) + a };
    int *runtime = (&a[1]) + 6 / STEP;
    struct Ref brace = { (6 / (int)(STEP * 2)) + a };
    return fixed != a + 2 || leading.ptr != a + 2 || runtime != a + 1 + 6 / n ||
           brace.ptr != a + 6 / (2 * n);
}

int main(void) {
    static int *enum_divisor = (a) + 6 / STEP;
    return file.ptr != a + 4 || enum_divisor != a + 3 || check(2) || check(3);
}
