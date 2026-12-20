/* Sprint 899: Win64 unwind rules at the generated entry prologue. */
__attribute__((noinline)) void empty_leaf(void) {}

__attribute__((noinline)) int leaf(void) { return 7; }

__attribute__((noinline)) int fixed(int value) {
    volatile char slots[64];
    slots[0] = (char)value;
    return slots[0] + 5;
}

__attribute__((noinline)) int large_fixed(int value) {
    volatile char slots[640];
    slots[0] = (char)value;
    slots[639] = (char)(value >> 1);
    return slots[0] + slots[639];
}

__attribute__((noinline)) int aligned(void) {
    _Alignas(32) volatile char slots[32];
    slots[0] = 29;
    return ((unsigned long long)&slots[0] & 31) == 0 ? slots[0] : 17;
}

__attribute__((noinline)) int probed(void) {
    volatile char slots[100000];
    slots[0] = 29;
    slots[99999] = 3;
    return slots[0] + slots[99999];
}

__attribute__((noinline)) double fp_work(double x) { return (x + 0.5) * 2; }

__attribute__((noinline)) int dynamic(int n) {
    volatile char slots[n];
    slots[0] = 14;
    slots[n - 1] = 23;
    return slots[0] + slots[n - 1];
}

/* A large caller and callee must agree on the actual RBP chain. */
__attribute__((noinline)) int frame_child(void *caller_fp, void *caller_ra) {
    volatile unsigned char slots[480];
    slots[479] = 39;
    if (!__builtin_frame_address(0) || __builtin_frame_address(1) != caller_fp ||
        __builtin_return_address(1) != caller_ra) return 41;
    return slots[479] != 39;
}

__attribute__((noinline)) int frame_chain(void) {
    volatile unsigned char slots[12000];
    slots[0] = 5;
    slots[11999] = 6;
    int result = frame_child(__builtin_frame_address(0), __builtin_return_address(0));
    return result + slots[0] + slots[11999] - 11;
}

volatile int observed;
int main(void) {
    observed = 37; /* Mark the body before the first call's shadow space. */
    empty_leaf();
    return leaf() + fixed(10) + large_fixed(20) + aligned() + probed() + (int)fp_work(2.0) + dynamic(30000) + frame_chain();
}
