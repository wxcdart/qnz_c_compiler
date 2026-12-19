#include <stdio.h>

static volatile int calls;

int small_frame(int x) {
    volatile int slot = x + 1;
    return slot + 3;
}

int small_frame_two_params(int x, int y) {
    volatile int slot = x - y;
    return slot ^ 5;
}

int no_frame(int x) {
    return x + 1;
}

int call_target(int x) {
    ++calls;
    return x * 2;
}

int calling_frame(int x) {
    volatile int slot = x + 1;
    return call_target(slot) + 1;
}

int incoming_stack_frame(int a, int b, int c, int d, int e, int f, int g, int h, int i) {
    return a + b + c + d + e + f + g + h + i;
}

int large_frame(int x) {
    volatile int slot[1024];
    slot[0] = x;
    slot[1023] = x + 11;
    return slot[0] + slot[1023];
}

int main(void) {
    if (small_frame(7) != 11 || small_frame(-9) != -5 ||
        small_frame_two_params(12, 4) != 13 || no_frame(7) != 8) return 1;
    if (calling_frame(7) != 17 || calls != 1) return 2;
    if (incoming_stack_frame(1, 2, 3, 4, 5, 6, 7, 8, 9) != 45 ||
        large_frame(4) != 19) return 3;
    puts("aarch64_leaf_frame: ok");
    return 0;
}
