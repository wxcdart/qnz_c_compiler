#include <stdio.h>
#include <stdint.h>

typedef __attribute__((aligned(1))) uint32_t u32_u1_global;

static uint32_t read_unaligned(const void *p) {
    typedef __attribute__((aligned(1))) uint32_t u32_u1_local;
    return *(const u32_u1_local *)p + *(const u32_u1_global *)p;
}

int main(void) {
    unsigned char buf[8] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08 };
    uint32_t v = read_unaligned(buf + 1);
    if (v != (0x05040302U + 0x05040302U)) {
        fprintf(stderr, "FAIL: v=0x%08x\n", v);
        return 1;
    }
    printf("PASS: typedef_aligned_attr\n");
    return 0;
}
