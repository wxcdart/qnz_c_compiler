/* Wrapped file array decay keeps the typed offset and completes the tail. */
static int a[6] = {3, 5, 7, 11, 17, 19};
static int *p = (a) + (2 * 1);
static int *q = ((a)) + ((1 + 2) - 1);
static int *r = ((int *)a) + (2 * 1) - 1;
static unsigned char *byte = ((unsigned char *)a) + (2 * 1);

int main(void) {
    if (p != &a[2] || q != &a[2] || r != &a[1]) return 1;
    if (byte != (unsigned char *)a + 2) return 2;
    *p = 29;
    return a[2] != 29 || *q != 29;
}
