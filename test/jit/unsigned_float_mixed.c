__attribute__((noinline)) static float from_right(unsigned u, float x) { return x - u; }
__attribute__((noinline)) static float from_left(unsigned u, float x) { return u - x; }
__attribute__((noinline)) static float signed_control(int s, float x) { return x - s; }

int main(void) {
    volatile unsigned u = 4294967196U;
    volatile unsigned mid = 2147483648U;
    volatile int s = -100;
    if (from_right(u, 1.0f) != -0x1p32f || from_left(u, 1.0f) != 0x1p32f) return 1;
    if (from_right(mid, 0.0f) != -0x1p31f || from_left(mid, 0.0f) != 0x1p31f) return 2;
    if (signed_control(s, 1.0f) != 101.0f || from_left(16777217U, 16777216.0f) != 0.0f) return 3;
    return 0;
}
