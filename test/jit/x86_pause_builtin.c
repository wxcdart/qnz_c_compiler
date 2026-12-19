#if defined(__x86_64__)
__attribute__((noinline)) static int pause_then_store(int *p) {
    *p = 1;
    __builtin_ia32_pause();
    *p = 2;
    return (__builtin_ia32_pause(), *p);
}
#endif

int main(void) {
#if defined(__x86_64__)
    int value = 0;
    if (pause_then_store(&value) != 2 || value != 2) return 1;
#endif
    return 0;
}
