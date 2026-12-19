/* Static long-double complex values use two element-size slots. */
#if defined(__x86_64__)
static volatile _Complex long double global = 1.25L + 2.5iL;
static volatile _Complex float sibling = 3.0f + 4.0if;
static volatile _Complex double pair = -5.0 + 6.0i;
static volatile unsigned after = 29;

int main(void) {
    static volatile _Complex long double local = 9.25L - 10.5iL;
    _Static_assert(sizeof(global) == 2 * sizeof(long double), "complex component slots");
    if (__real__ global != 1.25L || __imag__ global != 2.5L) return 1;
    if (__real__ local != 9.25L || __imag__ local != -10.5L) return 2;
    if (after != 29) return 3;
    if (__real__ sibling != 3.0f || __imag__ sibling != 4.0f) return 4;
    if (__real__ pair != -5.0 || __imag__ pair != 6.0) return 5;
    return 0;
}
#else
int main(void) { return 0; }
#endif
