#include <stdio.h>

int main(void) {
    const char *str = "hello";
    unsigned const char *txt = (unsigned const char *)str;
    signed volatile short s = -42;
    if (txt[0] != 'h' || txt[4] != 'o' || s != -42) {
        return 1;
    }
    return 0;
}
