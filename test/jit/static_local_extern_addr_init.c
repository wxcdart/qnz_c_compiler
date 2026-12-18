#include <stdio.h>

extern const int ext_val_a;
extern const int ext_val_b;

static int sum_extern_ptrs(void) {
    static const int *arr[] = { &ext_val_a, &ext_val_b };
    static const int *p = &ext_val_a;
    if (!arr[0] || !arr[1] || !p) return -1;
    return *arr[0] + *arr[1] + *p;
}

const int ext_val_a = 17;
const int ext_val_b = 25;

int main(void) {
    int s = sum_extern_ptrs();
    if (s != 59) {
        fprintf(stderr, "FAIL: sum=%d\n", s);
        return 1;
    }
    printf("PASS: static_local_extern_addr_init\n");
    return 0;
}
