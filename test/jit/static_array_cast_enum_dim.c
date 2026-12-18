#include <stdio.h>

enum E {
    E_ZERO = 0,
    E_MAX = 4
};

static int lookup(int i) {
    static const int a[((unsigned int)(E_MAX)) + 1] = { 10, 20, 30, 40, 50 };
    return a[i];
}

int main(void) {
    if (lookup(0) != 10 || lookup(4) != 50) {
        fprintf(stderr, "FAIL: lookup\n");
        return 1;
    }
    printf("PASS: static_array_cast_enum_dim\n");
    return 0;
}
