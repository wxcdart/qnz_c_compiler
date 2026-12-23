/* File scalar pointer arithmetic must use the type before each operator. */
static int a[6] = {3, 5, 7, 11, 17, 19};
static int *p = &a[1] + (2 * 1);
static int *q = &a[1] + ((1 + 2) - 1);
static int *r = (&a[1]) + (2 * 1);
static int *s = (int *)&a[1] + (2 * 1);
static unsigned char *outer = (unsigned char *)(&a[1] + (2 * 1));
static unsigned char *inner = ((unsigned char *)&a[1]) + (2 * 1);

int main(void) {
    if (p != &a[3] || q != &a[3] || r != &a[3] || s != &a[3]) return 1;
    if (outer != (unsigned char *)&a[3] || inner != (unsigned char *)&a[1] + 2) return 2;
    *r = 37;
    return a[3] != 37 || *s != 37;
}
