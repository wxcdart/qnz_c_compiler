#if defined(ABI_COMPATIBLE_ASM)
    .eabi_attribute 28, 3
    .section .note.GNU-stack,"",%progbits
#elif defined(ABI_UNTAGGED)
int main(void) { return 0; }
#elif defined(ABI_PROVIDER)
double adjust(double x) { return x + 1.0; }
#else
extern double adjust(double);
int main(void) { return adjust(1.5) == 2.5 ? 0 : 31; }
#endif
