/* Sprint 928: external SHN_COMMON symbols must link, be zero-filled,
 * keep their alignment, and not overlap each other or .bss. */
extern int common_buf[64];
extern int common_scalar;
extern int common_cache[16];

static int my_bss;

int main(void) {
    if (common_buf[0] != 0 || common_buf[63] != 0) return 1;
    if (common_scalar != 0 || common_cache[0] != 0) return 2;
    if (((unsigned long)common_cache & 63UL) != 0) return 3;
    common_buf[63] = 7;
    common_scalar = 42;
    common_cache[15] = 9;
    my_bss = 5;
    if (common_buf[63] != 7 || common_scalar != 42) return 4;
    if (common_cache[15] != 9 || my_bss != 5) return 5;
    if (common_buf[0] != 0) return 6;
    return 0;
}
