#include <stdio.h>
#include <stddef.h>

static const unsigned char arr[] = { 0x11, 0x22, 0x33, 0x44 };

static const struct {
    void *p;
    size_t n;
} s = { (void *)arr, sizeof arr };

int main(void) {
    const unsigned char *p = (const unsigned char *)s.p;
    if (s.n != 4 || p[0] != 0x11 || p[1] != 0x22 || p[2] != 0x33 || p[3] != 0x44) {
        fprintf(stderr, "FAIL: n=%zu p=%p\n", s.n, s.p);
        return 1;
    }
    printf("PASS: global_init_cast_array_decay\n");
    return 0;
}
