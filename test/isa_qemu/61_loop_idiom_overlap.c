/* An ordinary forward loop permits overlapping pointers. A synthesized
 * memcpy does not and cannot reproduce the forward loop's result. */
#include <stdio.h>

void copy_bytes(char *dst, const char *src, int n) {
    for (int i = 0; i < n; i++) dst[i] = src[i];
}

int main(void) {
    char buf[1024];
    for (int i = 0; i < 1024; ++i) buf[i] = (char)(i % 127);
    buf[0] = 43;
    copy_bytes(buf + 1, buf, 900);
    int i;
    for (i = 0; i <= 900 && buf[i] == 43; ++i) {}
    printf("%d\n", i);
    return i != 901 || buf[901] != (char)(901 % 127);
}
