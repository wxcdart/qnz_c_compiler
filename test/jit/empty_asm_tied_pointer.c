/* An empty asm tied register operand transfers pointer bits, not pointed-to data. */
int main(void) {
#if defined(__x86_64__)
    static const volatile int input = 19;
    int *output;
    __asm__ ("" : "=r" (output) : "0" (&input));
    if ((const volatile int *)output != &input) return 1;
    if (*(const volatile int *)output != 19) return 2;

    int ordinary = 31;
    int *same_type;
    __asm__ ("" : "=r" (same_type) : "0" (&ordinary));
    *same_type = 43;
    if (ordinary != 43) return 3;
#endif
    return 0;
}
