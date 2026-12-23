enum { step = 2 };
static int a[8];

int main(void) {
    int step = 1;
    int runtime = 1;
    static int *bad_shadow = (a) + (step * 1);
    static int *bad_runtime = ((int *)a) + runtime;
    return bad_shadow == bad_runtime;
}
