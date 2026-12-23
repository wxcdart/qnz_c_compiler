struct Ref { int *ptr; };
enum { STEP = 2 };
static int a[8];

int check(int n) {
    int STEP = n;
    int runtime = n;
    static int *scalar = (a) + 6 / STEP;
    static struct Ref brace = { (a + 8 / (int)(runtime * 2)) };
    static int *leading[] = { (6 / STEP) + a };
    static int *element = (&a[1]) + 6 / STEP;
    static int *cast = (int *)a + 6 / (runtime + 1);
    return scalar == brace.ptr || leading[0] == element || cast == a;
}
